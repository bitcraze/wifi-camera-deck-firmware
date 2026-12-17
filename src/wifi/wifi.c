#include "wifi.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <lwip/tcpip.h>
#include <lwip/netif.h>
#include "export/qcc74x_fw_api.h"
#include "export/export_macsw.h"
#include "wifi_mgmr_ext.h"
#include "wifi_mgmr.h"
#include "fhost_api.h"
#include "qcc74x_irq.h"
#include "qcc743_glb.h"
#include "rfparam_adapter.h"
#include "qcc74x_mtimer.h"
#include "consoleservice.h"
#include "network.h"
#include "wifi_channel.h"
#include "wifi_conn.h"
#include "wifi_internal.h"
#include "wifi_scan.h"
#include <string.h>
#include <stdbool.h>
#include <errno.h>

#define WIFI_STACK_SIZE (1536)

/* The stack of the WiFi event task, in words. Measured on hardware at most
 * 259 words used, over an AP start with the DHCP server, a station join with
 * a DHCP lease and with a static address, a failed join, a scan and a
 * disconnect (FreeRTOS high-water mark, 2026-12-02). A console line formats
 * into a buffer of CONSOLESERVICE_LINE_MAX bytes on the stack. */
#define WIFI_EVENT_STACK_WORDS  (768)
#define WIFI_EVENT_QUEUE_LENGTH (8)

typedef enum {
    WIFI_EVENT_CONN,      /* an SDK event for wifi_conn */
    WIFI_EVENT_ADDRESS,   /* the IPv4 address of the station changed */
    WIFI_EVENT_SCAN_DONE, /* the SDK reported CODE_WIFI_ON_SCAN_DONE */
} wifi_event_kind_t;

typedef struct {
    uint8_t  kind;        /* a wifi_event_kind_t */
    uint16_t status_code; /* WIFI_EVENT_CONN: the SDK status code of a disconnect, else 0 */
    uint32_t code;        /* WIFI_EVENT_CONN: the SDK event code */
} wifi_event_t;

static TaskHandle_t      wifi_fw_task;

/* The WiFi event task handles, one at a time, the work that the SDK events
 * hand over, outside the timer task. */
static QueueHandle_t s_event_queue;
static StaticQueue_t s_event_queue_storage;
static uint8_t       s_event_queue_buffer[WIFI_EVENT_QUEUE_LENGTH * sizeof(wifi_event_t)];
static StaticTask_t  s_event_task_storage;
static StackType_t   s_event_task_stack[WIFI_EVENT_STACK_WORDS];

int32_t wifi_set_ssid(const uint8_t *ssid, size_t len)
{
    return wifi_conn_set_ssid(ssid, len);
}

int32_t wifi_get_ssid(uint8_t *ssid, size_t size, size_t *len)
{
    return wifi_conn_get_ssid(ssid, size, len);
}

int32_t wifi_set_password(const char *password, size_t len)
{
    return wifi_conn_set_password(password, len);
}

int32_t wifi_set_mode(uint8_t mode)
{
    return wifi_conn_set_mode(mode);
}

int32_t wifi_get_mode(uint8_t *mode)
{
    return wifi_conn_get_mode(mode);
}

int32_t wifi_set_ap_channel(uint8_t channel)
{
    return wifi_conn_set_ap_channel(channel);
}

int32_t wifi_get_ap_channel(uint8_t *channel)
{
    return wifi_conn_get_ap_channel(channel);
}

int32_t wifi_set_country(const char *code, size_t len)
{
    return wifi_conn_set_country(code, len);
}

int32_t wifi_get_country(char code[2])
{
    return wifi_conn_get_country(code);
}

int32_t wifi_connect(const char **why)
{
    return wifi_conn_connect(why);
}

int32_t wifi_disconnect(void)
{
    return wifi_conn_disconnect();
}

int32_t wifi_get_state(wifi_conn_state_t *state)
{
    uint8_t value;
    int32_t err;

    if (state == NULL) {
        return -EINVAL;
    }
    err = wifi_conn_get_state(&value);
    if (err == 0) {
        *state = (wifi_conn_state_t)value;
    }
    return err;
}

int32_t wifi_get_fail_reason(uint8_t *reason)
{
    return wifi_conn_get_fail_reason(reason);
}

/* Queue an event for the WiFi event task. Does not block, so that it can be
 * called with the scheduler suspended and in the timer task. */
static bool post_event(uint8_t kind, uint32_t code, uint16_t status_code)
{
    wifi_event_t event = { .kind = kind, .status_code = status_code, .code = code };
    return xQueueSendToBack(s_event_queue, &event, 0) == pdTRUE;
}

static void wifi_event_task(void *arg)
{
    const TickType_t period = pdMS_TO_TICKS(WIFI_CONN_CHECK_PERIOD_MS);
    TickType_t last_check = xTaskGetTickCount();
    wifi_event_t event;

    (void)arg;
    for (;;) {
        TickType_t elapsed = xTaskGetTickCount() - last_check;
        if (elapsed >= period) {
            last_check += elapsed;
            wifi_conn_check_ap();
            elapsed = 0;
        }
        if (xQueueReceive(s_event_queue, &event, period - elapsed) != pdTRUE) {
            continue;
        }
        switch (event.kind) {
        case WIFI_EVENT_CONN:
            wifi_conn_handle_event(event.code, event.status_code);
            break;
        case WIFI_EVENT_ADDRESS:
            network_handle_address_change();
            break;
        case WIFI_EVENT_SCAN_DONE:
            wifi_scan_collect();
            break;
        default:
            break;
        }
    }
}

int32_t wifi_start_scan(void)
{
    wifi_conn_state_t wifi_state;
    if (wifi_get_state(&wifi_state) != 0) {
        return -EIO;
    }
    if (wifi_conn_get_ap_active() ||  /* A scan would take the radio off the AP's channel */
        wifi_state != WIFI_CONN_STATE_IDLE) {  /* A scan while not idle risks flooding the network queue and stall the deck */
        return -EPERM;
    }

    if (wifi_conn_prepare_scan() != 0) {
        return -EIO;
    }
    return wifi_scan_start();
}

int32_t wifi_get_scan_state(uint8_t *state)
{
    return wifi_scan_get_state(state);
}

int32_t wifi_get_scan_count(uint8_t *count)
{
    return wifi_scan_get_count(count);
}

int32_t wifi_get_scan_result(size_t index, uint8_t *buf, size_t size, size_t *len)
{
    return wifi_scan_get_result(index, buf, size, len);
}

struct netif *wifi_get_netif(uint8_t mode)
{
    return (struct netif *)fhost_to_net_if(mode == WIFI_MODE_AP ? MGMR_VIF_AP : MGMR_VIF_STA);
}

int32_t wifi_get_ap_silence(uint32_t *silent_ms)
{
    void *vif = fhost_to_mac_vif(MGMR_VIF_STA);
    const uint8_t ap = vif != NULL ? mac_vif_get_sta_ap_id(vif) : INVALID_STA_IDX;

    if (ap == INVALID_STA_IDX) {
        return -ENOTCONN;
    }
    /* In microseconds, wraps after 71 minutes. The frame time is read first,
     * so that it is not after the current time. */
    const uint32_t last_active_us = sta_idx_get_last_active(ap);
    *silent_ms = (inline_hal_machw_time() - last_active_us) / 1000u;
    return 0;
}

/* A null data frame to the AP: frame control (type data, subtype null, to the
 * distribution system), duration, then addresses 1 to 3: the AP, the deck and
 * the AP. */
#define NULL_FRAME_LEN 24u
#define NULL_FRAME_FC0 0x48u
#define NULL_FRAME_FC1_TO_DS 0x01u

void wifi_send_probe(void)
{
    void *vif = fhost_to_mac_vif(MGMR_VIF_STA);
    struct netif *netif = wifi_get_netif(WIFI_MODE_STATION);
    struct mac_addr bssid;
    uint16_t aid;
    int8_t rssi;

    if (vif == NULL || netif == NULL || mac_vif_get_sta_ap_id(vif) == INVALID_STA_IDX) {
        return;
    }
    mac_vif_get_sta_status(vif, &bssid, &aid, &rssi);

    /* The same frame as the keep-alive of the SDK. An AP that restarted, and
     * forgot the deck, answers it with a deauthentication. An ESP32 AP did not
     * answer an ARP request or a UDP datagram, and any frame that the AP
     * acknowledges keeps the SDK from checking the AP itself, which it does
     * with a null frame after 100 missed beacons. */
    uint8_t frame[NULL_FRAME_LEN] = {NULL_FRAME_FC0, NULL_FRAME_FC1_TO_DS};
    memcpy(&frame[4], &bssid, sizeof(bssid));
    memcpy(&frame[10], netif->hwaddr, sizeof(bssid));
    memcpy(&frame[16], &bssid, sizeof(bssid));
    (void)fhost_send_80211_frame(MGMR_VIF_STA, frame, sizeof(frame), 0, NULL, NULL);
}

/* Whether a station is connected */
static bool station_connected(void)
{
    uint8_t mode;
    uint8_t channel;
    bool connected;

    return wifi_conn_get_link(&mode, &channel, &connected) == 0 && connected && mode == WIFI_MODE_STATION;
}

int32_t wifi_get_rssi(int *rssi)
{
    if (rssi == NULL) {
        return -EINVAL;
    }
    if (!station_connected()) {
        return -ENOTCONN;
    }
    return wifi_mgmr_sta_rssi_get(rssi) == 0 ? 0 : -EIO;
}

int32_t wifi_get_channel(uint8_t *channel)
{
    uint8_t mode;
    uint8_t ap_channel;
    bool connected;
    int sta_channel = 0;

    if (channel == NULL || wifi_conn_get_link(&mode, &ap_channel, &connected) != 0) {
        return -EINVAL;
    }
    *channel = 0;
    if (!connected) {
        return 0;
    }
    if (mode == WIFI_MODE_AP) {
        *channel = ap_channel;
    } else if (wifi_mgmr_sta_channel_get(&sta_channel) == 0 && sta_channel > 0 && sta_channel <= UINT8_MAX) {
        *channel = (uint8_t)sta_channel;
    }
    return 0;
}

/* The channel of the station link in the SDK, zeros if it has none. */
static wifi_channel_t station_channel(void)
{
    struct fhost_vif_status status = { 0 };
    wifi_channel_t channel = { 0 };

    /* Without a channel the SDK gives zeros, and 0 is also PHY_CHNL_BW_20 */
    if (fhost_get_vif_status(MGMR_VIF_STA, &status) != 0 || status.chan.prim20_freq == 0) {
        return channel;
    }
    if (status.chan.type == PHY_CHNL_BW_20) {
        channel.width = 20;
    } else if (status.chan.type == PHY_CHNL_BW_40) {
        channel.width = 40;
    } else {
        return channel;
    }
    channel.center_freq = status.chan.center1_freq;
    return channel;
}

int32_t wifi_get_channel_width(uint8_t *width_mhz, uint16_t *center_mhz)
{
    wifi_channel_t channel = { 0 };
    uint8_t mode;
    uint8_t ap_channel;
    bool connected;
    const int32_t err = wifi_conn_get_link(&mode, &ap_channel, &connected);

    if (err != 0) {
        return err;
    }
    if (connected) {
        /* The AP of the deck is 20 MHz wide: start_ap() leaves the channel
         * type of the SDK at 0. */
        channel = mode == WIFI_MODE_AP ? wifi_channel_20mhz(ap_channel) : station_channel();
    }
    if (width_mhz != NULL) {
        *width_mhz = channel.width;
    }
    if (center_mhz != NULL) {
        *center_mhz = channel.center_freq;
    }
    return 0;
}

int32_t wifi_get_bssid(uint8_t bssid[WIFI_MAC_LEN])
{
    uint8_t mode;
    uint8_t channel;
    bool connected;
    int ret;

    if (bssid == NULL || wifi_conn_get_link(&mode, &channel, &connected) != 0) {
        return -EINVAL;
    }
    memset(bssid, 0, WIFI_MAC_LEN);
    if (!connected) {
        return 0;
    }
    ret = mode == WIFI_MODE_AP ? wifi_mgmr_ap_mac_get(bssid) : wifi_mgmr_sta_get_bssid(bssid);
    if (ret != 0) {
        memset(bssid, 0, WIFI_MAC_LEN);
        return -EIO;
    }
    return 0;
}

int32_t wifi_get_mac(uint8_t mac[WIFI_MAC_LEN])
{
    if (mac == NULL) {
        return -EINVAL;
    }
    return wifi_mgmr_sta_mac_get(mac) == 0 ? 0 : -EIO;
}

int32_t wifi_get_ap_clients(uint8_t *count)
{
    return wifi_conn_get_ap_clients(count);
}

/* Called by the SDK in the timer task, with the scheduler suspended, so it
 * must not block: the work that takes a lock is queued to the WiFi event
 * task. */
void wifi_event_handler(uint32_t code)
{
    if (code == CODE_WIFI_ON_CONNECTING || code == CODE_WIFI_ON_CONNECTED || code == CODE_WIFI_ON_DISCONNECT ||
        code == CODE_WIFI_ON_AP_STARTED || code == CODE_WIFI_ON_AP_STOPPED || code == CODE_WIFI_ON_AP_STA_ADD ||
        code == CODE_WIFI_ON_AP_STA_DEL) {
        /* Read now: the code belongs to this disconnect. */
        uint16_t status_code = code == CODE_WIFI_ON_DISCONNECT ? wifi_mgmr_sta_info_status_code_get() : 0;
        if (!post_event(WIFI_EVENT_CONN, code, status_code)) {
            CONSOLE_WARN(WIFI, "Internal event %u lost, the connection state may be wrong", (unsigned)code);
        }
    } else if (code == CODE_WIFI_ON_GOT_IP || code == CODE_WIFI_ON_LOST_IP) {
        if (!post_event(WIFI_EVENT_ADDRESS, code, 0)) {
            CONSOLE_WARN(WIFI, "Internal event %u lost, the network state may be wrong", (unsigned)code);
        }
    }
    switch (code) {
        case CODE_WIFI_ON_INIT_DONE: {
            wifi_mgmr_init();
        } break;
        case CODE_WIFI_ON_MGMR_DONE: {
            /* 802.11d off: the WiFi manager would otherwise take the country
             * of the AP joined, from its beacons, in place of wifi.country.
             * wifi_mgmr_init() turns it on, so this comes after it. The
             * country itself is applied by wifi.connect and wifi.scan. */
            wifiMgmr.ieee80211d_enable = false;
            /* No network is joined until a client invokes wifi.connect. */
            wifi_conn_set_ready();
        } break;
        case CODE_WIFI_ON_CONNECTED:
        case CODE_WIFI_ON_GOT_IP:
        case CODE_WIFI_ON_DISCONNECT:
        case CODE_WIFI_ON_LOST_IP:
        case CODE_WIFI_ON_AP_STARTED:
        case CODE_WIFI_ON_AP_STOPPED:
        case CODE_WIFI_ON_AP_STA_ADD:
        case CODE_WIFI_ON_AP_STA_DEL: {
            /* Queued above */
        } break;
        case CODE_WIFI_ON_SCAN_DONE: {
            /* Collect outside the WiFi manager, which reports the event. */
            if (!post_event(WIFI_EVENT_SCAN_DONE, 0, 0)) {
                CONSOLE_WARN(WIFI, "Scan done, but the results could not be collected");
            }
        } break;
        case CODE_WIFI_ON_CONNECTING: {
        } break;
        case CODE_WIFI_ON_SCAN_DONE_ONJOIN: {
            /* The scan of a join, not of wifi_start_scan(). */
        } break;
        default: {
            printf("[WIFI] Unknown event code %u\r\n", code);
        }
    }
}

int32_t wifi_init(void)
{
    s_event_queue = xQueueCreateStatic(WIFI_EVENT_QUEUE_LENGTH, sizeof(wifi_event_t), s_event_queue_buffer,
                                       &s_event_queue_storage);
    if (s_event_queue == NULL) {
        CONSOLE_ERROR(WIFI, "Failed to create the event queue");
        return -1;
    }
    if (xTaskCreateStatic(wifi_event_task, "wifi_evt", WIFI_EVENT_STACK_WORDS, NULL, TASK_PRIORITY_WIFI_EVENT,
                          s_event_task_stack, &s_event_task_storage) == NULL) {
        CONSOLE_ERROR(WIFI, "Failed to create the event task");
        return -1;
    }
    if (wifi_conn_init() != 0) {
        return -1;
    }
    if (wifi_scan_init() != 0) {
        return -1;
    }
    if (0 != rfparam_init(0, NULL, 0)) {
        CONSOLE_ERROR(WIFI, "Radio initialization failed");
        return -1;
    }

    for (int i = 0; i < 100; i++) {
        qcc74x_mtimer_delay_ms(10);
    }

    /* Returns nothing, so it cannot be checked. Called directly before the
     * firmware task is created. */
    tcpip_init(NULL, NULL);

    GLB_PER_Clock_UnGate(GLB_AHB_CLOCK_IP_WIFI_PHY | GLB_AHB_CLOCK_IP_WIFI_MAC_PHY | GLB_AHB_CLOCK_IP_WIFI_PLATFORM);
    GLB_AHB_MCU_Software_Reset(GLB_AHB_MCU_SW_WIFI);

    extern void interrupt0_handler(void);
    qcc74x_irq_attach(WIFI_IRQn, (irq_callback)interrupt0_handler, NULL);
    qcc74x_irq_enable(WIFI_IRQn);

    if (xTaskCreate(wifi_main, (char *)"fw", WIFI_STACK_SIZE, NULL, TASK_PRIORITY_WIFI, &wifi_fw_task) != pdPASS) {
        CONSOLE_ERROR(WIFI, "Failed to create the firmware task");
        return -1;
    }
    return 0;
}

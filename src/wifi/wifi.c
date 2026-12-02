#include "wifi.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <lwip/tcpip.h>
#include <lwip/netif.h>
#include "export/qcc74x_fw_api.h"
#include "wifi_mgmr_ext.h"
#include "wifi_mgmr.h"
#include "qcc74x_irq.h"
#include "qcc743_glb.h"
#include "rfparam_adapter.h"
#include "qcc74x_mtimer.h"
#include "consoleservice.h"
#include "wifi_conn.h"
#include "wifi_scan.h"
#include "wifi_dev_credentials.h" /* TEMPORARY: dev credentials */
#include <string.h>
#include <stdbool.h>
#include <errno.h>

#define WIFI_STACK_SIZE (1536)

/* The stack of the WiFi event task, in words. Measured on hardware at most
 * 163 words used, by a disconnect event and by scan collection, before the
 * console lines were added: a console line formats into a buffer of
 * CONSOLESERVICE_LINE_MAX bytes on the stack. */
#define WIFI_EVENT_STACK_WORDS  (512)
#define WIFI_EVENT_QUEUE_LENGTH (8)

typedef enum {
    WIFI_EVENT_CONN,         /* an SDK event for wifi_conn */
    WIFI_EVENT_SCAN_DONE,    /* the SDK reported CODE_WIFI_ON_SCAN_DONE */
    WIFI_EVENT_DHCP_TIMEOUT, /* the DHCP timer of wifi_conn ran out */
    WIFI_EVENT_DEV_CONNECT,  /* TEMPORARY: dev credentials */
} wifi_event_kind_t;

typedef struct {
    uint8_t  kind;        /* a wifi_event_kind_t */
    uint16_t status_code; /* WIFI_EVENT_CONN: the SDK status code of a disconnect, else 0 */
    uint32_t code;        /* WIFI_EVENT_CONN: the SDK event code */
} wifi_event_t;

static TaskHandle_t      wifi_fw_task;

/* The WiFi event task handles, one at a time, the work that the SDK events
 * and the DHCP timer hand over, outside the timer task. */
static QueueHandle_t s_event_queue;
static StaticQueue_t s_event_queue_storage;
static uint8_t       s_event_queue_buffer[WIFI_EVENT_QUEUE_LENGTH * sizeof(wifi_event_t)];
static StaticTask_t  s_event_task_storage;
static StackType_t   s_event_task_stack[WIFI_EVENT_STACK_WORDS];
static volatile bool wifi_connected = false;
static volatile bool got_ip         = false;

bool wifi_get_connected(void)
{
    return wifi_connected;
}

bool wifi_get_network_ready(void)
{
    return got_ip;
}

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

int32_t wifi_connect(void)
{
    return wifi_conn_connect();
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

int32_t wifi_get_ip_info(uint8_t ip[4], uint8_t netmask[4], uint8_t gateway[4], uint8_t dns[4])
{
    uint32_t addr = 0;
    uint32_t mask = 0;
    uint32_t gw = 0;
    uint32_t dns_addr = 0;

    if (ip == NULL || netmask == NULL || gateway == NULL || dns == NULL) {
        return -EINVAL;
    }
    if (got_ip && wifi_sta_ip4_addr_get(&addr, &mask, &gw, &dns_addr) != 0) {
        addr = mask = gw = dns_addr = 0;
    }
    /* In network byte order already: copy the bytes as they are. */
    memcpy(ip, &addr, 4);
    memcpy(netmask, &mask, 4);
    memcpy(gateway, &gw, 4);
    memcpy(dns, &dns_addr, 4);
    return 0;
}

/* Queue an event for the WiFi event task. Does not block, so that it can be
 * called with the scheduler suspended and in the timer task. */
static bool post_event(uint8_t kind, uint32_t code, uint16_t status_code)
{
    wifi_event_t event = { .kind = kind, .status_code = status_code, .code = code };
    return xQueueSendToBack(s_event_queue, &event, 0) == pdTRUE;
}

/* The connected line. Runs in the WiFi event task, not in the SDK's event
 * handler, which must not block. */
static void report_connected(void)
{
    int channel = 0;
    int rssi = 0;
    struct netif *netif = wifi_get_netif();

    if (netif == NULL || ip4_addr_isany(netif_ip4_addr(netif))) {
        return;
    }
    if (wifi_mgmr_sta_channel_get(&channel) != 0) {
        channel = 0;
    }
    if (wifi_get_rssi(&rssi) != 0) {
        rssi = 0;
    }
    CONSOLE_INFO(WIFI, "Connected, channel %d, signal %d dBm, IP %s", channel, rssi,
                 ip4addr_ntoa(netif_ip4_addr(netif)));
    printf("[WIFI] Gateway: %s\r\n", ip4addr_ntoa(netif_ip4_gw(netif)));
    printf("[WIFI] Netmask: %s\r\n", ip4addr_ntoa(netif_ip4_netmask(netif)));
}

static void wifi_event_task(void *arg)
{
    wifi_event_t event;

    (void)arg;
    for (;;) {
        if (xQueueReceive(s_event_queue, &event, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        switch (event.kind) {
        case WIFI_EVENT_CONN:
            wifi_conn_handle_event(event.code, event.status_code);
            if (event.code == CODE_WIFI_ON_GOT_IP) {
                report_connected();
            }
            break;
        case WIFI_EVENT_SCAN_DONE:
            wifi_scan_collect();
            break;
        case WIFI_EVENT_DHCP_TIMEOUT:
            wifi_conn_handle_dhcp_timeout();
            break;
        case WIFI_EVENT_DEV_CONNECT: /* TEMPORARY: dev credentials */
            wifi_dev_credentials_connect();
            break;
        default:
            break;
        }
    }
}

/* Runs in the timer task. */
static void wifi_dhcp_timeout(void)
{
    if (!post_event(WIFI_EVENT_DHCP_TIMEOUT, 0, 0)) {
        CONSOLE_WARN(WIFI, "Internal event lost, the connection state may be wrong");
    }
}

int32_t wifi_start_scan(void)
{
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

struct netif *wifi_get_netif(void)
{
    return (struct netif *)fhost_to_net_if(0);
}

int32_t wifi_get_rssi(int *rssi)
{
    if (rssi == NULL) {
        return -EINVAL;
    }
    return wifi_mgmr_sta_rssi_get(rssi) == 0 ? 0 : -EIO;
}

/* Called by the SDK in the timer task, with the scheduler suspended, so it
 * must not block: the work that takes a lock is queued to the WiFi event
 * task. */
void wifi_event_handler(uint32_t code)
{
    if (code == CODE_WIFI_ON_CONNECTING || code == CODE_WIFI_ON_CONNECTED || code == CODE_WIFI_ON_GOT_IP ||
        code == CODE_WIFI_ON_LOST_IP || code == CODE_WIFI_ON_DISCONNECT) {
        /* Read now: the code belongs to this disconnect. */
        uint16_t status_code = code == CODE_WIFI_ON_DISCONNECT ? wifi_mgmr_sta_info_status_code_get() : 0;
        if (!post_event(WIFI_EVENT_CONN, code, status_code)) {
            CONSOLE_WARN(WIFI, "Internal event %u lost, the connection state may be wrong", (unsigned)code);
        }
    }
    switch (code) {
        case CODE_WIFI_ON_INIT_DONE: {
            wifi_mgmr_init();
        } break;
        case CODE_WIFI_ON_MGMR_DONE: {
            /* No network is joined until a client invokes wifi.connect. */
            wifi_conn_set_ready();
            post_event(WIFI_EVENT_DEV_CONNECT, 0, 0); /* TEMPORARY: dev credentials */
        } break;
        case CODE_WIFI_ON_CONNECTED: {
            wifi_connected = true;
        } break;
        case CODE_WIFI_ON_GOT_IP: {
            /* The connected line is printed by the WiFi event task. */
            got_ip = true;
        } break;
        case CODE_WIFI_ON_DISCONNECT: {
            wifi_connected = false;
            got_ip         = false;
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
        case CODE_WIFI_ON_LOST_IP: {
            got_ip = false;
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
    if (wifi_conn_init(wifi_dhcp_timeout) != 0) {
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

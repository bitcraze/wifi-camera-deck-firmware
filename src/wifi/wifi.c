#include "wifi.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "timers.h"
#include <lwip/tcpip.h>
#include <lwip/netif.h>
#include "export/qcc74x_fw_api.h"
#include "wifi_mgmr_ext.h"
#include "wifi_mgmr.h"
#include "fhost_wpa.h"
#include "qcc74x_irq.h"
#include "qcc743_glb.h"
#include "rfparam_adapter.h"
#include "qcc74x_mtimer.h"
#include "wifi_conn.h"
#include "wifi_scan.h"
#include "apiservice.h"
#include "led.h"
#include <string.h>
#include <stdbool.h>
#include <errno.h>

#define WIFI_STACK_SIZE (1536)

static TaskHandle_t      wifi_fw_task;
/* The WiFi manager is initialized and can join a network. */
static volatile bool s_mgmr_ready   = false;
static volatile bool wifi_connected = false;
static volatile bool got_ip         = false;

/* Guards the SDK calls that leave and join a network, so that they are not
 * interleaved. */
static SemaphoreHandle_t network_lock;
static StaticSemaphore_t network_lock_storage;

/* Guards s_conn. */
static SemaphoreHandle_t s_conn_lock;
static StaticSemaphore_t s_conn_lock_storage;
static wifi_conn_t       s_conn;

/* Runs out when a join has been connected without an IP address for
 * WIFI_CONN_DHCP_TIMEOUT_MS. */
static TimerHandle_t     s_dhcp_timer;
static StaticTimer_t     s_dhcp_timer_storage;

/* Guards the scan list and the scan start tick. */
static SemaphoreHandle_t s_scan_lock;
static StaticSemaphore_t s_scan_lock_storage;
static wifi_scan_list_t  s_scan_list;
/* Tick when the running scan was started, to leave out older SDK scan items. */
static TickType_t        s_scan_start_tick;

static uint32_t now_ms(void);

bool wifi_get_connected(void)
{
    return wifi_connected;
}

bool wifi_get_network_ready(void)
{
    return got_ip;
}

static void notify_conn_changes(uint8_t changed)
{
    if (changed & WIFI_CONN_CHANGED_FAIL_REASON) {
        apiservice_notify("wifi.fail_reason");
    }
    if (changed & WIFI_CONN_CHANGED_STATE) {
        apiservice_notify("wifi.state");
    }
}

int32_t wifi_set_ssid(const uint8_t *ssid, size_t len)
{
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    int32_t err = wifi_conn_set_ssid(&s_conn, ssid, len);
    xSemaphoreGive(s_conn_lock);
    return err;
}

int32_t wifi_get_ssid(uint8_t *ssid, size_t size, size_t *len)
{
    if (ssid == NULL || len == NULL || size < WIFI_CONN_SSID_MAX_LEN) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    memcpy(ssid, s_conn.ssid, s_conn.ssid_len);
    *len = s_conn.ssid_len;
    xSemaphoreGive(s_conn_lock);
    return 0;
}

int32_t wifi_set_password(const char *password, size_t len)
{
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    int32_t err = wifi_conn_set_password(&s_conn, password, len);
    xSemaphoreGive(s_conn_lock);
    return err;
}

/* Leave the network, or stop a join that is running. Called with
 * network_lock held. */
static void wifi_leave(void)
{
    if (wifi_sta_disconnect() != 0) {
        /* Not connected, but a join may still be running; stop it. */
        fhost_wpa_remove_vif(0);
    }
}

int32_t wifi_connect(void)
{
    wifi_mgmr_sta_connect_params_t conn_param = { 0 };
    bool was_active;
    int32_t changed;
    int32_t err = 0;

    if (!s_mgmr_ready) {
        return -EAGAIN;
    }
    xSemaphoreTake(network_lock, portMAX_DELAY);

    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    was_active = s_conn.active;
    changed = wifi_conn_begin(&s_conn);
    if (changed >= 0) {
        memcpy(conn_param.ssid, s_conn.ssid, s_conn.ssid_len);
        conn_param.ssid_len = s_conn.ssid_len;
        memcpy(conn_param.key, s_conn.password, s_conn.password_len);
        conn_param.key_len = s_conn.password_len;
    }
    xSemaphoreGive(s_conn_lock);
    xTimerStop(s_dhcp_timer, 0);

    if (changed < 0) {
        xSemaphoreGive(network_lock);
        return changed;
    }

    if (was_active) {
        wifi_leave();
    }
    conn_param.use_dhcp = 1;
    /* Full scan so the best AP is picked, not the first SSID match */
    conn_param.scan_mode = 1;

    printf("[WIFI] Connecting to %.*s...\r\n", (int)conn_param.ssid_len, (const char *)conn_param.ssid);
    if (wifi_mgmr_sta_connect(&conn_param) != 0) {
        err = -EIO;
    } else if (wifi_mgmr_sta_autoconnect_enable() != 0) {
        wifi_leave();
        err = -EIO;
    }
    memset(&conn_param, 0, sizeof(conn_param));

    if (err != 0) {
        xSemaphoreTake(s_conn_lock, portMAX_DELAY);
        changed |= wifi_conn_end(&s_conn);
        xSemaphoreGive(s_conn_lock);
    }
    xSemaphoreGive(network_lock);

    notify_conn_changes((uint8_t)changed);
    return err;
}

int32_t wifi_disconnect(void)
{
    uint8_t changed;
    bool was_active;
    int32_t err = 0;

    xSemaphoreTake(network_lock, portMAX_DELAY);

    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    was_active = s_conn.active;
    changed = wifi_conn_end(&s_conn);
    xSemaphoreGive(s_conn_lock);
    xTimerStop(s_dhcp_timer, 0);

    if (s_mgmr_ready) {
        if (wifi_mgmr_sta_autoconnect_disable() != 0) {
            err = -EIO;
        }
        if (was_active) {
            wifi_leave();
        }
    }
    xSemaphoreGive(network_lock);

    printf("[WIFI] Disconnect\r\n");
    notify_conn_changes(changed);
    return err;
}

int32_t wifi_get_state(uint8_t *state)
{
    if (state == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    *state = s_conn.state;
    xSemaphoreGive(s_conn_lock);
    return 0;
}

int32_t wifi_get_fail_reason(uint8_t *reason)
{
    if (reason == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    *reason = s_conn.fail_reason;
    xSemaphoreGive(s_conn_lock);
    return 0;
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

/* Runs in the timer task. */
static void wifi_dhcp_timeout(TimerHandle_t timer)
{
    (void)timer;
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    uint8_t changed = wifi_conn_check_dhcp_timeout(&s_conn, now_ms());
    xSemaphoreGive(s_conn_lock);
    if (changed) {
        printf("[WIFI] No IP address\r\n");
    }
    notify_conn_changes(changed);
}

/* Updates the connection state on an SDK event. Runs in the timer task,
 * pended by wifi_event_handler(), with the SDK status code of a disconnect in
 * status_code. */
static void wifi_conn_event(void *unused, uint32_t code_and_status)
{
    (void)unused;
    const uint32_t code = code_and_status >> 16;
    const uint16_t status_code = (uint16_t)(code_and_status & 0xffffu);
    uint8_t changed = 0;

    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    switch (code) {
    case CODE_WIFI_ON_CONNECTING:
        changed = wifi_conn_on_connecting(&s_conn);
        break;
    case CODE_WIFI_ON_CONNECTED:
        changed = wifi_conn_on_connected(&s_conn, now_ms());
        break;
    case CODE_WIFI_ON_GOT_IP:
        changed = wifi_conn_on_got_ip(&s_conn);
        break;
    case CODE_WIFI_ON_LOST_IP:
        changed = wifi_conn_on_lost_ip(&s_conn, now_ms());
        break;
    case CODE_WIFI_ON_DISCONNECT:
        changed = wifi_conn_on_disconnect(&s_conn, status_code);
        break;
    default:
        break;
    }
    uint8_t state = s_conn.state;
    uint8_t reason = s_conn.fail_reason;
    xSemaphoreGive(s_conn_lock);

    if (state == WIFI_CONN_STATE_CONNECTED) {
        xTimerReset(s_dhcp_timer, 0);
    } else {
        xTimerStop(s_dhcp_timer, 0);
    }
    if (code == CODE_WIFI_ON_DISCONNECT) {
        printf("[WIFI] Status code %u, state %u, fail reason %u\r\n", status_code, state, reason);
    }
    notify_conn_changes(changed);
}

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

int32_t wifi_start_scan(void)
{
    wifi_mgmr_scan_params_t params = { 0 };
    int32_t err;

    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    err = wifi_scan_list_begin(&s_scan_list, now_ms());
    if (err == 0) {
        s_scan_start_tick = xTaskGetTickCount();
        /* Active scan of all channels. The SDK rejects it while another
         * scan runs, for example the scan of an auto-reconnect join. */
        if (wifi_mgmr_sta_scan(&params) != 0) {
            wifi_scan_list_fail(&s_scan_list);
            err = -EAGAIN;
        }
    }
    xSemaphoreGive(s_scan_lock);

    if (err == 0) {
        printf("[WIFI] Scan started\r\n");
    } else if (err == -EAGAIN) {
        printf("[WIFI] Scan could not be started, the WiFi is busy\r\n");
    }
    if (err != -EBUSY) {
        apiservice_notify("wifi.scan_state");
    }
    return err;
}

/* Called with s_scan_lock held, for every item in the SDK scan list. */
static void wifi_scan_add_item(void *env, void *arg, wifi_mgmr_scan_item_t *item)
{
    (void)env;
    (void)arg;
    /* The SDK list also holds items from earlier scans. */
    if ((int32_t)(item->timestamp_lastseen - s_scan_start_tick) < 0) {
        return;
    }
    size_t ssid_len = item->ssid_len < 0 ? 0 : (size_t)item->ssid_len;
    wifi_scan_list_add(&s_scan_list, (const uint8_t *)item->ssid, ssid_len, item->rssi, item->channel,
                       item->auth, item->bssid);
}

/* Runs in the timer task, after the SDK reported that a scan is done. */
static void wifi_scan_collect(void *unused1, uint32_t unused2)
{
    (void)unused1;
    (void)unused2;
    bool changed;
    size_t count;

    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    if (s_scan_list.state == WIFI_SCAN_STATE_SCANNING) {
        wifi_mgmr_scan_ap_all(NULL, NULL, wifi_scan_add_item);
    }
    changed = wifi_scan_list_finish(&s_scan_list);
    count = s_scan_list.count;
    xSemaphoreGive(s_scan_lock);

    if (changed) {
        printf("[WIFI] Scan done, %u AP(s)\r\n", (unsigned)count);
        apiservice_notify("wifi.scan_state");
    }
}

int32_t wifi_get_scan_state(uint8_t *state)
{
    if (state == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    *state = s_scan_list.state;
    xSemaphoreGive(s_scan_lock);
    return 0;
}

int32_t wifi_get_scan_count(uint8_t *count)
{
    if (count == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    *count = s_scan_list.state == WIFI_SCAN_STATE_DONE ? (uint8_t)s_scan_list.count : 0;
    xSemaphoreGive(s_scan_lock);
    return 0;
}

int32_t wifi_get_scan_result(size_t index, uint8_t *buf, size_t size, size_t *len)
{
    int32_t err;

    if (buf == NULL || len == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    err = wifi_scan_list_encode(&s_scan_list, index, buf, size, len);
    xSemaphoreGive(s_scan_lock);
    return err;
}

struct netif *wifi_get_netif(void)
{
    return (struct netif *)fhost_to_net_if(0);
}

static int wifi_start_firmware_task(void)
{
    printf("Starting wifi...\r\n");

    GLB_PER_Clock_UnGate(GLB_AHB_CLOCK_IP_WIFI_PHY | GLB_AHB_CLOCK_IP_WIFI_MAC_PHY | GLB_AHB_CLOCK_IP_WIFI_PLATFORM);
    GLB_AHB_MCU_Software_Reset(GLB_AHB_MCU_SW_WIFI);

    extern void interrupt0_handler(void);
    qcc74x_irq_attach(WIFI_IRQn, (irq_callback)interrupt0_handler, NULL);
    qcc74x_irq_enable(WIFI_IRQn);

    xTaskCreate(wifi_main, (char *)"fw", WIFI_STACK_SIZE, NULL, TASK_PRIORITY_WIFI, &wifi_fw_task);

    return 0;
}

/* Called by the SDK in the timer task, with the scheduler suspended, so it
 * must not block: the work that takes a lock is pended to the timer task. */
void wifi_event_handler(uint32_t code)
{
    if (code == CODE_WIFI_ON_CONNECTING || code == CODE_WIFI_ON_CONNECTED || code == CODE_WIFI_ON_GOT_IP ||
        code == CODE_WIFI_ON_LOST_IP || code == CODE_WIFI_ON_DISCONNECT) {
        /* Read now: the code belongs to this disconnect. */
        uint16_t status_code = code == CODE_WIFI_ON_DISCONNECT ? wifi_mgmr_sta_info_status_code_get() : 0;
        if (xTimerPendFunctionCall(wifi_conn_event, NULL, (code << 16) | status_code, 0) != pdPASS) {
            printf("[WIFI] Event %u lost, the connection state may be stale\r\n", code);
        }
    }
    switch (code) {
        case CODE_WIFI_ON_INIT_DONE: {
            printf("[WIFI] Init done\r\n");
            wifi_mgmr_init();
        } break;
        case CODE_WIFI_ON_MGMR_DONE: {
            /* No network is joined until a client invokes wifi.connect. */
            printf("[WIFI] Manager done\r\n");
            s_mgmr_ready = true;
        } break;
        case CODE_WIFI_ON_CONNECTED: {
            printf("[WIFI] Connected\r\n");
            wifi_connected = true;
        } break;
        case CODE_WIFI_ON_GOT_IP: {
            printf("[WIFI] Got IP address - also it's Friday!\r\n");

            struct netif *netif = (struct netif *)fhost_to_net_if(0);
            if (netif && !ip4_addr_isany(netif_ip4_addr(netif))) {
                printf("[WIFI] IP address: %s\r\n", ip4addr_ntoa(netif_ip4_addr(netif)));
                printf("[WIFI] Gateway: %s\r\n", ip4addr_ntoa(netif_ip4_gw(netif)));
                printf("[WIFI] Netmask: %s\r\n", ip4addr_ntoa(netif_ip4_netmask(netif)));
            }
            got_ip = true;
        } break;
        case CODE_WIFI_ON_DISCONNECT: {
            printf("[WIFI] Disconnected\r\n");
            wifi_connected = false;
            got_ip         = false;
            led_set_blink(LED_SRV, 500);
        } break;
        case CODE_WIFI_ON_SCAN_DONE: {
            /* Collect outside the WiFi manager, which reports the event. */
            if (xTimerPendFunctionCall(wifi_scan_collect, NULL, 0, 0) != pdPASS) {
                printf("[WIFI] Scan done, but the results could not be collected\r\n");
            }
        } break;
        case CODE_WIFI_ON_CONNECTING: {
            printf("[WIFI] Connecting\r\n");
        } break;
        case CODE_WIFI_ON_SCAN_DONE_ONJOIN: {
            /* The scan of a join, not of wifi_start_scan(). */
        } break;
        case CODE_WIFI_ON_LOST_IP: {
            printf("[WIFI] Lost IP\r\n");
            led_set_blink(LED_SRV, 500);
            got_ip = false;
        } break;
        default: {
            printf("[WIFI] Unknown event code %u\r\n", code);
        }
    }
}

void wifi_init(void)
{
    network_lock = xSemaphoreCreateMutexStatic(&network_lock_storage);
    s_conn_lock  = xSemaphoreCreateMutexStatic(&s_conn_lock_storage);
    wifi_conn_init(&s_conn);
    s_dhcp_timer = xTimerCreateStatic("dhcp", pdMS_TO_TICKS(WIFI_CONN_DHCP_TIMEOUT_MS), pdFALSE, NULL,
                                      wifi_dhcp_timeout, &s_dhcp_timer_storage);
    s_scan_lock  = xSemaphoreCreateMutexStatic(&s_scan_lock_storage);
    wifi_scan_list_init(&s_scan_list);
    printf("[INIT] Initializing PHY RF...\r\n");
    if (0 != rfparam_init(0, NULL, 0)) {
        printf("PHY RF init failed!\r\n");
        while (1) {
        }
    }
    printf("[INIT] PHY RF init success!\r\n");

    for (int i = 0; i < 100; i++) {
        qcc74x_mtimer_delay_ms(10);
    }

}

void wifi_start(void)
{
    printf("[INIT] Initializing TCP/IP stack...\r\n");
    tcpip_init(NULL, NULL);

    printf("[INIT] Starting WiFi firmware...\r\n");
    wifi_start_firmware_task(); /* Seems like this be called directly after tcpip_init */
}

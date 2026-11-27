#include "wifi.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"
#include <lwip/tcpip.h>
#include <lwip/netif.h>
#include "export/qcc74x_fw_api.h"
#include "wifi_mgmr_ext.h"
#include "wifi_mgmr.h"
#include "qcc74x_irq.h"
#include "qcc743_glb.h"
#include "rfparam_adapter.h"
#include "qcc74x_mtimer.h"
#include "wifi_conn.h"
#include "wifi_scan.h"
#include "led.h"
#include <string.h>
#include <stdbool.h>
#include <errno.h>

#define WIFI_STACK_SIZE (1536)

static TaskHandle_t      wifi_fw_task;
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

int32_t wifi_get_state(uint8_t *state)
{
    return wifi_conn_get_state(state);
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

/* Runs in the timer task, pended by wifi_event_handler(), with the SDK
 * status code of a disconnect in the low 16 bits. */
static void wifi_conn_event(void *unused, uint32_t code_and_status)
{
    (void)unused;
    wifi_conn_handle_event(code_and_status >> 16, (uint16_t)(code_and_status & 0xffffu));
}

int32_t wifi_start_scan(void)
{
    return wifi_scan_start();
}

/* Runs in the timer task, after the SDK reported that a scan is done. */
static void wifi_scan_done_event(void *unused1, uint32_t unused2)
{
    (void)unused1;
    (void)unused2;
    wifi_scan_collect();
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
            wifi_conn_set_ready();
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
            if (xTimerPendFunctionCall(wifi_scan_done_event, NULL, 0, 0) != pdPASS) {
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
    wifi_conn_init();
    wifi_scan_init();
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

#include "wifi.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include <lwip/tcpip.h>
#include <lwip/netif.h>
#include "export/qcc74x_fw_api.h"
#include "wifi_mgmr_ext.h"
#include "wifi_mgmr.h"
#include "qcc74x_irq.h"
#include "qcc743_glb.h"
#include "rfparam_adapter.h"
#include "qcc74x_mtimer.h"
#include "wifi_config.h"
#include "led.h"
#include <string.h>
#include <stdbool.h>
#include <errno.h>

#define WIFI_SSID     CAMERA_DECK_WIFI_SSID
#define WIFI_PASSWORD CAMERA_DECK_WIFI_PASSWORD

#define WIFI_STACK_SIZE (1536)

static TaskHandle_t      wifi_fw_task;
static volatile bool wifi_connected = false;
static volatile bool got_ip         = false;
static bool          auto_reconnect = false;

bool wifi_get_connected(void)
{
    return wifi_connected;
}

bool wifi_get_network_ready(void)
{
    return got_ip;
}

int32_t wifi_set_auto_reconnect(bool enable)
{
    int err = enable ? wifi_mgmr_sta_autoconnect_enable() : wifi_mgmr_sta_autoconnect_disable();

    if (err != 0) {
        return -EIO;
    }
    auto_reconnect = enable;
    return 0;
}

int32_t wifi_get_auto_reconnect(bool *enable)
{
    if (enable == NULL) {
        return -EINVAL;
    }
    *enable = auto_reconnect;
    return 0;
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

void wifi_event_handler(uint32_t code)
{
    switch (code) {
        case CODE_WIFI_ON_INIT_DONE: {
            printf("[WIFI] Init done\r\n");
            wifi_mgmr_init();
        } break;
        case CODE_WIFI_ON_MGMR_DONE: {
            printf("[WIFI] Manager done\r\n");

            wifi_mgmr_sta_connect_params_t conn_param = { 0 };
            strncpy(conn_param.ssid, WIFI_SSID, sizeof(conn_param.ssid));
            conn_param.ssid_len = strlen(WIFI_SSID);
            strncpy(conn_param.key, WIFI_PASSWORD, sizeof(conn_param.key));
            conn_param.key_len  = strlen(WIFI_PASSWORD);
            conn_param.use_dhcp = 1;
            /* Full scan so the best AP is picked, not the first SSID match */
            conn_param.scan_mode = 1;

            printf("[WIFI] Connecting to %s...\r\n", WIFI_SSID);
            wifi_mgmr_sta_connect(&conn_param);
            wifi_set_auto_reconnect(true);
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

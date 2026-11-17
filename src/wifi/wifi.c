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

/* Guards the network name and the disconnect/connect sequence. */
static SemaphoreHandle_t network_lock;
static StaticSemaphore_t network_lock_storage;
static char              network_name[WIFI_NETWORK_NAME_MAX_LEN + 1] = WIFI_SSID;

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

/* Called with network_lock held. */
static int wifi_connect(const char *name, const char *password)
{
    wifi_mgmr_sta_connect_params_t conn_param = { 0 };
    strncpy(conn_param.ssid, name, sizeof(conn_param.ssid));
    conn_param.ssid_len = strlen(name);
    strncpy(conn_param.key, password, sizeof(conn_param.key));
    conn_param.key_len  = strlen(password);
    conn_param.use_dhcp = 1;
    /* Full scan so the best AP is picked, not the first SSID match */
    conn_param.scan_mode = 1;

    printf("[WIFI] Connecting to %s...\r\n", name);
    return wifi_mgmr_sta_connect(&conn_param);
}

int32_t wifi_set_network(const char *name, const char *password)
{
    int32_t err = 0;

    if (name == NULL || password == NULL || name[0] == '\0' ||
        strlen(name) > WIFI_NETWORK_NAME_MAX_LEN || strlen(password) > MGMR_KEY_LEN) {
        return -EINVAL;
    }
    xSemaphoreTake(network_lock, portMAX_DELAY);
    strcpy(network_name, name);
    if (wifi_sta_disconnect() != 0) {
        /* Not connected, but a join may still be running; stop it so the new one starts now. */
        fhost_wpa_remove_vif(0);
    }
    if (wifi_connect(name, password) != 0) {
        err = -EIO;
    }
    xSemaphoreGive(network_lock);
    return err;
}

int32_t wifi_get_network_name(char *name, size_t size)
{
    if (name == NULL || size < WIFI_NETWORK_NAME_MAX_LEN + 1) {
        return -EINVAL;
    }
    xSemaphoreTake(network_lock, portMAX_DELAY);
    strcpy(name, network_name);
    xSemaphoreGive(network_lock);
    return 0;
}

static void wifi_startup_connect(void *unused1, uint32_t unused2)
{
    xSemaphoreTake(network_lock, portMAX_DELAY);
    wifi_connect(network_name, WIFI_PASSWORD);
    xSemaphoreGive(network_lock);
    wifi_set_auto_reconnect(true);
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
            bool startup_connect_queued = xTimerPendFunctionCall(wifi_startup_connect, NULL, 0, 0) == pdPASS;
            configASSERT(startup_connect_queued);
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
    network_lock = xSemaphoreCreateMutexStatic(&network_lock_storage);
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

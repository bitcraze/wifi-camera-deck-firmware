#include "udp_server.h"
#include "camera.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <lwip/tcpip.h>
#include <lwip/api.h>
#include <lwip/netif.h>
#include <lwip/stats.h>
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

#ifdef CONFIG_DISABLE_CONSOLE
#define printf(...) ((void)0)
#endif

/* WiFi Configuration */
#define WIFI_SSID     CAMERA_DECK_WIFI_SSID
#define WIFI_PASSWORD CAMERA_DECK_WIFI_PASSWORD
#define UDP_SERVER_PORT 5005

#define WIFI_STACK_SIZE         (1536)
#define TASK_PRIORITY_FW        (16)
#define MJPEG_SERVER_STACK_SIZE (4096)
#define MJPEG_SERVER_PRIORITY   (15)

/* IRIS UDP packet format */
#define CAMERA_DECK_PACKET_PAYLOAD_SIZE 1400U

typedef struct __attribute__((packed)) {
    uint32_t frame_nmbr;
    uint32_t packet_idx;
    uint32_t packet_nmbr;
    uint8_t  payload[CAMERA_DECK_PACKET_PAYLOAD_SIZE];
} camera_deck_packet_t;

static TaskHandle_t wifi_fw_task;
static TaskHandle_t mjpeg_server_task_handle;

static volatile bool wifi_connected = false;
static volatile bool got_ip         = false;

static __attribute__((aligned(32))) ATTR_NOINIT_PSRAM_SECTION uint8_t http_frame_buf[MAX_JPEG_FRAME_SIZE];

static uint8_t current_mjpeg_quality = 60;
static uint8_t current_fps_divider = 1;

extern struct stats_ lwip_stats;


static void blink_error()
{
    led_set_srv_blink(true);
}

static int wifi_start_firmware_task(void)
{
    printf("Starting wifi...\r\n");

    GLB_PER_Clock_UnGate(GLB_AHB_CLOCK_IP_WIFI_PHY | GLB_AHB_CLOCK_IP_WIFI_MAC_PHY | GLB_AHB_CLOCK_IP_WIFI_PLATFORM);
    GLB_AHB_MCU_Software_Reset(GLB_AHB_MCU_SW_WIFI);

    extern void interrupt0_handler(void);
    qcc74x_irq_attach(WIFI_IRQn, (irq_callback)interrupt0_handler, NULL);
    qcc74x_irq_enable(WIFI_IRQn);

    xTaskCreate(wifi_main, (char *)"fw", WIFI_STACK_SIZE, NULL, TASK_PRIORITY_FW, &wifi_fw_task);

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

            printf("[WIFI] Connecting to %s...\r\n", WIFI_SSID);
            wifi_mgmr_sta_connect(&conn_param);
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
            blink_error();
        } break;
        case CODE_WIFI_ON_LOST_IP: {
            printf("[WIFI] Lost IP\r\n");
            blink_error();
            got_ip = false;
        } break;
        default: {
            printf("[WIFI] Unknown event code %u\r\n", code);
        }
    }
}

static void mjpeg_udp_server_task(void *arg)
{
    struct netconn *conn;
    struct netbuf  *inbuf;
    ip_addr_t       client_addr;
    u16_t           client_port;
    err_t           err;

    printf("[UDP] Waiting for WiFi IP...\r\n");
    while (!got_ip) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    led_set_ap_blink(false);
    led_set_ap(true);
    printf("[UDP] Starting UDP server on port %d\r\n", UDP_SERVER_PORT);

    conn = netconn_new(NETCONN_UDP);
    if (conn == NULL) {
        printf("[UDP] Failed to create netconn\r\n");
        blink_error();
        vTaskDelete(NULL);
        return;
    }

    err = netconn_bind(conn, IP_ADDR_ANY, UDP_SERVER_PORT);
    if (err != ERR_OK) {
        printf("[UDP] Failed to bind to port %d: %d\r\n", UDP_SERVER_PORT, err);
        netconn_delete(conn);
        blink_error();
        vTaskDelete(NULL);
        return;
    }

    printf("[UDP] Waiting for client on port %d...\r\n", UDP_SERVER_PORT);

    /* Block until a client sends a packet - used only to discover the destination */
    err = netconn_recv(conn, &inbuf);
    if (err != ERR_OK) {
        printf("[UDP] Failed to receive client registration: %d\r\n", err);
        blink_error();
        netconn_delete(conn);
        vTaskDelete(NULL);
        return;
    }
    client_addr = *netbuf_fromaddr(inbuf);
    client_port = netbuf_fromport(inbuf);
    netbuf_delete(inbuf);

    printf("[UDP] Client registered: %s:%d - streaming started\r\n",
           ipaddr_ntoa(&client_addr), client_port);
    camera_set_client_connected(true);
    led_set_srv(true);

    /* Drain any stale frames accumulated before the client arrived */
    {
        Frame_info_t  discard;
        QueueHandle_t q = camera_get_queue();
        while (xQueueReceive(q, &discard, 0) == pdTRUE) {
            camera_pop_frame();
        }
    }

    uint32_t      frames_sent        = 0;
    uint32_t      last_captured_count = camera_get_total_frames();
    uint32_t      last_sent_count    = 0;
    uint64_t      last_fps_time      = qcc74x_mtimer_get_time_ms();
    QueueHandle_t q                  = camera_get_queue();

    uint8_t skip_next_frame = 0;
    uint32_t num_consecutive_successful_sends = 0;

    uint32_t max_mem_used = 0;
    uint32_t total_frames_captured = 0;

    while (1) {
        total_frames_captured++;
        if (!got_ip || !wifi_connected) {
            printf("[UDP] Lost WiFi IP - stopping stream\r\n");
            camera_set_client_connected(false);
            netconn_close(conn);
            netconn_delete(conn);
            blink_error();
            vTaskDelete(NULL);
            return;
        }

        Frame_info_t frame_info;
        if (xQueueReceive(q, &frame_info, pdMS_TO_TICKS(1000)) != pdTRUE) {
            continue;
        }

        uint32_t frame_len = frame_info.len;
        if (frame_len == 0 || frame_len > MAX_JPEG_FRAME_SIZE) {
            printf("[UDP] Invalid frame length: %u\r\n", frame_len);
            camera_pop_frame();
            continue;
        }

        /* Copy frame from MJPEG hardware buffer and release the slot */
        memcpy(http_frame_buf, frame_info.data, frame_len);
        camera_pop_frame();

        if (frame_info.frame_number % current_fps_divider != 0) {
            continue;
        }

        if (skip_next_frame) {
            printf("[UDP] Skipping frame %u to adjust quality\r\n", frame_info.frame_number);
            skip_next_frame = 0;
            continue;
        }

        /* Split frame into camera_deck_packet_t UDP datagrams */
        uint32_t total_pkts = (frame_len + CAMERA_DECK_PACKET_PAYLOAD_SIZE - 1U) / CAMERA_DECK_PACKET_PAYLOAD_SIZE;
        bool     send_ok    = true;
        uint16_t time_per_pkt_ms = 20 / (total_pkts); /* Aim for ~30 FPS total, adjust per packet */ 
        uint16_t deadline = 20;
        uint64_t start_time = qcc74x_mtimer_get_time_ms();
        for (uint32_t i = 0; i < total_pkts && send_ok; i++) {
            uint32_t offset   = i * CAMERA_DECK_PACKET_PAYLOAD_SIZE;
            uint32_t copy_len = frame_len - offset;
            if (copy_len > CAMERA_DECK_PACKET_PAYLOAD_SIZE) {
                copy_len = CAMERA_DECK_PACKET_PAYLOAD_SIZE;
            }

            struct netbuf *outbuf = netbuf_new();
            if (outbuf == NULL) {
                printf("[UDP] netbuf alloc failed at packet %u\r\n", i);
                send_ok = false;
                break;
            }

            camera_deck_packet_t *pkt;
            bool successful_alloc = false;
            while(1) {
                pkt = (camera_deck_packet_t *)netbuf_alloc(outbuf, sizeof(camera_deck_packet_t));
                max_mem_used = (lwip_stats.mem.used > max_mem_used) ? lwip_stats.mem.used : max_mem_used;
                if (pkt != NULL) {
                    successful_alloc = true;
                    break;
                }
                uint64_t elapsed_ms = qcc74x_mtimer_get_time_ms() - start_time;
                if (elapsed_ms >= deadline * current_fps_divider) {
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(1));
            }

            if (!successful_alloc) {
                printf("[UDP] Deadline exceeded at packet %u.\r\n", i);
                netbuf_delete(outbuf);
                send_ok = false;
                break;
            }
            // camera_deck_packet_t *pkt = (camera_deck_packet_t *)netbuf_alloc(outbuf, sizeof(camera_deck_packet_t));
            // if (pkt == NULL) {
            //     printf("[UDP] netbuf data alloc failed at packet %u\r\n", i);
            //     netbuf_delete(outbuf);
            //     send_ok = false;
            //     break;
            // }

            pkt->frame_nmbr  = frame_info.frame_number;
            pkt->packet_idx  = i;
            pkt->packet_nmbr = total_pkts;
            memset(pkt->payload, 0, CAMERA_DECK_PACKET_PAYLOAD_SIZE);
            memcpy(pkt->payload, http_frame_buf + offset, copy_len);

            led_set_srv(false);
            err = netconn_sendto(conn, outbuf, &client_addr, client_port);
            led_set_srv(true);

            netbuf_delete(outbuf);

            if (err != ERR_OK) {
                printf("[UDP] Send failed at packet %u/%u: %d\r\n", i, total_pkts, err);
                send_ok = false;
            }

            // uint64_t elapsed_ms = qcc74x_mtimer_get_time_ms() - start_time;
            // int delay_ms = (int)(time_per_pkt_ms * (i + 1)) - (int)elapsed_ms;
            // if (delay_ms > 0) {
            //     vTaskDelay(pdMS_TO_TICKS(delay_ms));
            // }
        }

        if (send_ok) {
            frames_sent++;
            num_consecutive_successful_sends++;

            uint64_t current_time = qcc74x_mtimer_get_time_ms();
            if (current_time - last_fps_time >= 1000) {
                uint32_t total_captured     = camera_get_total_frames();
                uint32_t frames_captured    = total_captured - last_captured_count;
                uint32_t frames_sent_period = frames_sent - last_sent_count;
                uint32_t elapsed_ms         = (uint32_t)(current_time - last_fps_time);

                if (elapsed_ms > 0) {
                    float capture_fps = (float)frames_captured * 1000.0f / (float)elapsed_ms;
                    float sent_fps    = (float)frames_sent_period * 1000.0f / (float)elapsed_ms;
                    printf("[CAMERA] Capture FPS: %.2f | Sent FPS: %.2f (total captured: %d, total sent: %d, max mem used: %lu, avail: %lu)\r\n",
                           capture_fps, sent_fps, total_captured, frames_sent, max_mem_used, lwip_stats.mem.avail);
                }

                last_captured_count = total_captured;
                last_sent_count     = frames_sent;
                last_fps_time       = current_time;
            }
        } 
        #if ADJUST_QUALITY
        uint8_t reduce_quality = !send_ok || (float) lwip_stats.mem.used / (float) lwip_stats.mem.avail > DECREASE_QUALITY_AT_MEM_USED_PERCENTAGE;
        
        if (reduce_quality) {
            if ((PREFER_QUALITY_OVER_FPS && current_fps_divider >= MAX_FPS_DIVIDER) || (!PREFER_QUALITY_OVER_FPS && current_mjpeg_quality > 10)) {
                skip_next_frame = 0;
                uint8_t old_quality = current_mjpeg_quality;
                current_mjpeg_quality = (uint8_t) (current_mjpeg_quality * MULTIPLICATIVE_DECREASE_ON_FAILURE); // +1 to ensure we increase a bit at least.
                current_mjpeg_quality = (current_mjpeg_quality > 10) ? current_mjpeg_quality : 10;
                if (current_mjpeg_quality != old_quality) {
                    camera_set_mjpeg_quality(current_mjpeg_quality);
                }
            } else {
                current_fps_divider++;
            }
            num_consecutive_successful_sends = 0;
        }

        uint8_t increase_quality = ((!reduce_quality)
            && (num_consecutive_successful_sends % (INCREAESE_QUALITY_AFTER_SUCCESSFUL_SENDS / current_fps_divider) == (INCREAESE_QUALITY_AFTER_SUCCESSFUL_SENDS / current_fps_divider) - 1));

        if (increase_quality) {
            if ((PREFER_QUALITY_OVER_FPS && current_mjpeg_quality >= 60) || (!PREFER_QUALITY_OVER_FPS && current_fps_divider > 1)) {
                current_fps_divider--;
                current_fps_divider = (current_fps_divider > 1) ? current_fps_divider : 1;
            } else {
                uint8_t old_quality = current_mjpeg_quality;
                current_mjpeg_quality = (uint8_t)(current_mjpeg_quality * MULTIPLICATIVE_INCREASE_ON_SUCCESS + 1);
                current_mjpeg_quality = (current_mjpeg_quality < 60) ? current_mjpeg_quality : 60;
                if (current_mjpeg_quality != old_quality) {
                    camera_set_mjpeg_quality(current_mjpeg_quality);
                }
            }
        }
        #endif
        // printf("Memory stats: avail=%u, used=%u, max_used=%u\r\n", lwip_stats.mem.avail, lwip_stats.mem.used);
    }
}

void udp_server_init(void)
{
    printf("[INIT] Initializing PHY RF...\r\n");
    if (0 != rfparam_init(0, NULL, 0)) {
        printf("PHY RF init failed!\r\n");
        while (1) {
        }
    }
    printf("[INIT] PHY RF init success!\r\n");

    /* Small delay for RF to stabilize */
    for (int i = 0; i < 100; i++) {
        qcc74x_mtimer_delay_ms(10);
    }

    printf("[INIT] Initializing TCP/IP stack...\r\n");
    tcpip_init(NULL, NULL);

    printf("[INIT] Starting WiFi firmware...\r\n");
    wifi_start_firmware_task();
}

void udp_server_start_task(void)
{
    if (xTaskCreate(mjpeg_udp_server_task, "udp_server", MJPEG_SERVER_STACK_SIZE,
                    NULL, MJPEG_SERVER_PRIORITY, &mjpeg_server_task_handle) != pdPASS) {
        printf("Failed to create UDP server task!\r\n");
        while (1) {
        }
    }
}

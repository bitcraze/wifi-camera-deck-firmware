#include "mjpegstreamer.h"
#include "app_config.h"
#include "wifi.h"
#include "camera.h"
#include "udp_registration.h"
#include "consoleservice.h"
#include "mem.h"
#include "FreeRTOS.h"
#include "task.h"
#include <lwip/api.h>
#include <lwip/stats.h>
#include "qcc74x_core.h"
#include "qcc74x_mtimer.h"
#include <string.h>
#include <stdbool.h>

#define MJPEG_SERVER_STACK_SIZE (4096)

#define CAMERA_DECK_PACKET_PAYLOAD_SIZE 1400U

typedef struct __attribute__((packed)) {
    uint32_t frame_nmbr;
    uint32_t packet_idx;
    uint32_t packet_nmbr;
    uint8_t  payload[CAMERA_DECK_PACKET_PAYLOAD_SIZE];
} camera_deck_packet_t;

static TaskHandle_t mjpegstreamer_task_handle;
static volatile mjpegstreamer_state_t s_state = MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK;

static __attribute__((aligned(32))) ATTR_NOINIT_PSRAM_SECTION uint8_t http_frame_buf[MAX_JPEG_FRAME_SIZE];

static uint8_t current_fps_divider   = 1;

extern struct stats_ lwip_stats;

/* How often the STATS line and the problem summary are printed. */
#define MJPEGSTREAMER_REPORT_INTERVAL_MS 60000u

/* Problems that can repeat at a high rate: counted and printed in one line
 * every MJPEGSTREAMER_REPORT_INTERVAL_MS, only when one is non-zero. */
typedef struct {
    uint32_t invalid_frames;
    uint32_t skipped_frames;
    uint32_t no_memory;     /* no buffer for a packet */
    uint32_t too_slow;      /* no buffer for a packet in time */
    uint32_t send_failures;
} stream_problems_t;

static void report_problems(stream_problems_t *problems)
{
    const uint32_t not_sent = problems->no_memory + problems->too_slow + problems->send_failures;
    if (problems->invalid_frames == 0u && problems->skipped_frames == 0u && not_sent == 0u) {
        return;
    }
    CONSOLE_WARN(STREAM, "Last %u s: %lu frames not sent (%lu out of memory, %lu too slow, "
                 "%lu send errors), %lu skipped, %lu invalid",
                 (unsigned)(MJPEGSTREAMER_REPORT_INTERVAL_MS / 1000u), (unsigned long)not_sent,
                 (unsigned long)problems->no_memory, (unsigned long)problems->too_slow,
                 (unsigned long)problems->send_failures, (unsigned long)problems->skipped_frames,
                 (unsigned long)problems->invalid_frames);
    memset(problems, 0, sizeof(*problems));
}

static void report_stats(uint32_t frames_sent, uint32_t elapsed_ms)
{
    int rssi = 0;
    const uint32_t fps_x10 = elapsed_ms > 0u ? (uint32_t)((uint64_t)frames_sent * 10000u / elapsed_ms) : 0u;

    if (wifi_get_rssi(&rssi) != 0) {
        rssi = 0;
    }
    CONSOLE_INFO(STATS, "%lu.%lu fps, signal %d dBm, %lu KB memory free", (unsigned long)(fps_x10 / 10u),
                 (unsigned long)(fps_x10 % 10u), rssi, (unsigned long)(kfree_size() / 1024u));
}

static void mjpegstreamer_task(void *arg)
{
    struct netconn *conn;
    udp_client_endpoint_t client;
    err_t           err;

    printf("[UDP] Waiting for WiFi to be ready...\r\n");
    s_state = MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK;
    while (!wifi_get_network_ready()) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    printf("[UDP] Starting UDP server on port %d\r\n", MJPEGSTREAMER_UDP_PORT);

    conn = netconn_new(NETCONN_UDP);
    if (conn == NULL) {
        CONSOLE_ERROR(STREAM, "Not started, out of memory");
        s_state = MJPEGSTREAMER_STATE_FAILED;
        vTaskDelete(NULL);
        return;
    }

    err = netconn_bind(conn, IP_ADDR_ANY, MJPEGSTREAMER_UDP_PORT);
    if (err != ERR_OK) {
        CONSOLE_ERROR(STREAM, "Not started, port %d not available (%d)", MJPEGSTREAMER_UDP_PORT, err);
        netconn_delete(conn);
        s_state = MJPEGSTREAMER_STATE_FAILED;
        vTaskDelete(NULL);
        return;
    }

    CONSOLE_INFO(STREAM, "Waiting for a client on port %d", MJPEGSTREAMER_UDP_PORT);
    s_state = MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT;

    /* Block until a client sends a packet - used only to discover the destination */
    udp_registration_result_t registration_result = udp_registration_receive(conn, &client, &err);
    if (registration_result != UDP_REGISTRATION_RECEIVED) {
        CONSOLE_ERROR(STREAM, "Stopped, client registration failed (%d)", err);
        s_state = MJPEGSTREAMER_STATE_FAILED;
        netconn_delete(conn);
        vTaskDelete(NULL);
        return;
    }

    CONSOLE_INFO(STREAM, "Streaming to %s:%d", ipaddr_ntoa(&client.addr), client.port);
    camera_set_client_connected(true);
    s_state = MJPEGSTREAMER_STATE_STREAMING;
    udp_registration_enable_polling(conn);

    /* Drain any stale frames accumulated before the client arrived */
    camera_discard_pending_frames();

    uint32_t      frames_sent        = 0;
    uint32_t      last_captured_count = camera_get_total_frames();
    uint32_t      last_sent_count    = 0;
    uint64_t      last_fps_time      = qcc74x_mtimer_get_time_ms();
    uint32_t      report_sent_count  = 0;
    uint64_t      last_report_time   = last_fps_time;
    stream_problems_t problems       = { 0 };

    uint8_t skip_next_frame = 0;
    uint32_t num_consecutive_successful_sends = 0;

    uint32_t max_mem_used = 0;
    uint32_t total_frames_captured = 0;

    while (1) {
        total_frames_captured++;
        if (!wifi_get_network_ready() || !wifi_get_connected()) {
            CONSOLE_INFO(STREAM, "Paused, WiFi disconnected");
            camera_set_client_connected(false);
            s_state = MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK;
            while (!wifi_get_network_ready() || !wifi_get_connected()) {
                vTaskDelay(pdMS_TO_TICKS(100));
            }
            CONSOLE_INFO(STREAM, "Resumed");
            camera_discard_pending_frames();
            camera_set_client_connected(true);
            s_state = MJPEGSTREAMER_STATE_STREAMING;
            continue;
        }

        udp_client_endpoint_t previous_client = client;
        registration_result = udp_registration_poll_latest(conn, &client, &err);
        if (registration_result == UDP_REGISTRATION_RECEIVED) {
            if (udp_client_endpoint_equal(&previous_client, &client)) {
                printf("[UDP] Client registration refreshed: %s:%d\r\n",
                       ipaddr_ntoa(&client.addr), client.port);
            } else {
                CONSOLE_INFO(STREAM, "Streaming to %s:%d", ipaddr_ntoa(&client.addr), client.port);
            }
            camera_discard_pending_frames();
        } else if (registration_result == UDP_REGISTRATION_ERROR) {
            printf("[UDP] Failed to poll client registration: %d\r\n", err);
        }

        uint64_t now = qcc74x_mtimer_get_time_ms();
        if (now - last_report_time >= MJPEGSTREAMER_REPORT_INTERVAL_MS) {
            report_stats(frames_sent - report_sent_count, (uint32_t)(now - last_report_time));
            report_problems(&problems);
            report_sent_count = frames_sent;
            last_report_time  = now;
        }

        frame_info_t frame_info;
        if (!camera_receive_frame(&frame_info, 1000)) {
            continue;
        }

        uint32_t frame_len = frame_info.len;
        if (frame_len == 0 || frame_len > MAX_JPEG_FRAME_SIZE) {
            printf("[UDP] Invalid frame length: %u\r\n", frame_len);
            problems.invalid_frames++;
            camera_release_frame(&frame_info);
            continue;
        }

        /* Copy frame from MJPEG hardware buffer and release the slot */
        memcpy(http_frame_buf, frame_info.data, frame_len);
        if (!camera_release_frame(&frame_info)) {
            continue;  /* a restart happened; the copy may be overwritten */
        }

        if (frame_info.frame_number % current_fps_divider != 0) {
            continue;
        }

        if (skip_next_frame) {
            printf("[UDP] Skipping frame %u to adjust quality\r\n", frame_info.frame_number);
            problems.skipped_frames++;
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
                problems.no_memory++;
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
                problems.too_slow++;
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

            err = netconn_sendto(conn, outbuf, &client.addr, client.port);

            netbuf_delete(outbuf);

            if (err != ERR_OK) {
                printf("[UDP] Send failed at packet %u/%u: %d\r\n", i, total_pkts, err);
                problems.send_failures++;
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

        uint8_t current_mjpeg_quality = camera_get_mjpeg_quality();

        if (reduce_quality) {
            if ((PREFER_QUALITY_OVER_FPS && current_fps_divider >= MAX_FPS_DIVIDER) || (!PREFER_QUALITY_OVER_FPS && current_mjpeg_quality > 10)) {
                skip_next_frame = 0;
                uint8_t new_quality = (uint8_t) (current_mjpeg_quality * MULTIPLICATIVE_DECREASE_ON_FAILURE);
                new_quality = (new_quality > 10) ? new_quality : 10;
                if (new_quality != current_mjpeg_quality) {
                    camera_set_mjpeg_quality(new_quality);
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
                uint8_t new_quality = (uint8_t)(current_mjpeg_quality * MULTIPLICATIVE_INCREASE_ON_SUCCESS + 1);
                new_quality = (new_quality < 60) ? new_quality : 60;
                if (new_quality != current_mjpeg_quality) {
                    camera_set_mjpeg_quality(new_quality);
                }
            }
        }
        #endif
    }
}

void mjpegstreamer_init(void)
{
}

mjpegstreamer_state_t mjpegstreamer_get_state(void)
{
    return s_state;
}

void mjpegstreamer_start(void)
{
    if (xTaskCreate(mjpegstreamer_task, "mjpegstreamer", MJPEG_SERVER_STACK_SIZE,
                    NULL, TASK_PRIORITY_MJPEGSTREAMER, &mjpegstreamer_task_handle) != pdPASS) {
        CONSOLE_ERROR(STREAM, "Out of memory, stopped");
        while (1) {
        }
    }
}

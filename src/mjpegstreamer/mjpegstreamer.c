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
#include <errno.h>

#define MJPEG_SERVER_STACK_SIZE (4096)

#define CAMERA_DECK_PACKET_PAYLOAD_SIZE 1400U

/* A frame is given up only when no packet buffer comes free for this long: on a weak link that
 * still works a buffer comes free sooner, however long the whole frame takes. */
#define PACKET_BUFFER_WAIT_MAX_MS 1000U
#define CLIENT_CHECK_INTERVAL_MS  100U

typedef struct __attribute__((packed)) {
    uint32_t frame_nmbr;
    uint32_t packet_idx;
    uint32_t packet_nmbr;
    uint8_t  payload[CAMERA_DECK_PACKET_PAYLOAD_SIZE];
} camera_deck_packet_t;

static TaskHandle_t mjpegstreamer_task_handle;
static volatile mjpegstreamer_state_t s_state = MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK;

static __attribute__((aligned(32))) ATTR_NOINIT_PSRAM_SECTION uint8_t http_frame_buf[MAX_JPEG_FRAME_SIZE];

extern struct stats_ lwip_stats;

/* How often the STATS line and the problem summary are printed. */
#define MJPEGSTREAMER_REPORT_INTERVAL_MS 60000u

/* Problems that can repeat at a high rate: counted and printed in one line
 * every MJPEGSTREAMER_REPORT_INTERVAL_MS, only when one is non-zero. */
typedef struct {
    uint32_t invalid_frames;
    uint32_t no_memory;     /* no buffer for a packet */
    uint32_t too_slow;      /* no buffer for a packet in time */
    uint32_t send_failures;
} stream_problems_t;

static void report_problems(stream_problems_t *problems)
{
    const uint32_t not_sent = problems->no_memory + problems->too_slow + problems->send_failures;
    if (problems->invalid_frames == 0u && not_sent == 0u) {
        return;
    }
    CONSOLE_WARN(STREAM, "Last %u s: %lu frames not sent (%lu out of memory, %lu too slow, "
                 "%lu send errors), %lu invalid",
                 (unsigned)(MJPEGSTREAMER_REPORT_INTERVAL_MS / 1000u), (unsigned long)not_sent,
                 (unsigned long)problems->no_memory, (unsigned long)problems->too_slow,
                 (unsigned long)problems->send_failures, (unsigned long)problems->invalid_frames);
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

        uint32_t      frame_len;
        uint32_t      frame_number;
        const int32_t taken = camera_take_frame(http_frame_buf, sizeof(http_frame_buf), &frame_len, &frame_number,
                                                1000);
        if (taken == -EMSGSIZE) {
            printf("[UDP] Invalid frame length: %u\r\n", frame_len);
            problems.invalid_frames++;
            continue;
        }
        if (taken != 0) {
            continue;
        }

        /* Split frame into camera_deck_packet_t UDP datagrams */
        uint32_t total_pkts = (frame_len + CAMERA_DECK_PACKET_PAYLOAD_SIZE - 1U) / CAMERA_DECK_PACKET_PAYLOAD_SIZE;
        bool     send_ok    = true;
        uint64_t last_client_check_ms = qcc74x_mtimer_get_time_ms();
        for (uint32_t i = 0; i < total_pkts && send_ok; i++) {
            /* On a weak link a frame can take seconds; a new viewer gets the next frame instead.
             * Checked now and then: on every packet the check costs throughput. */
            const uint64_t now_ms = qcc74x_mtimer_get_time_ms();
            if (now_ms - last_client_check_ms >= CLIENT_CHECK_INTERVAL_MS) {
                udp_client_endpoint_t latest = client;
                last_client_check_ms         = now_ms;
                if (udp_registration_poll_latest(conn, &latest, &err) == UDP_REGISTRATION_RECEIVED &&
                    !udp_client_endpoint_equal(&latest, &client)) {
                    client = latest;
                    CONSOLE_INFO(STREAM, "Streaming to %s:%d", ipaddr_ntoa(&client.addr), client.port);
                    send_ok = false;
                    break;
                }
            }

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
            const uint64_t wait_start = qcc74x_mtimer_get_time_ms();
            while(1) {
                pkt = (camera_deck_packet_t *)netbuf_alloc(outbuf, sizeof(camera_deck_packet_t));
                max_mem_used = (lwip_stats.mem.used > max_mem_used) ? lwip_stats.mem.used : max_mem_used;
                if (pkt != NULL) {
                    successful_alloc = true;
                    break;
                }
                if (qcc74x_mtimer_get_time_ms() - wait_start >= PACKET_BUFFER_WAIT_MAX_MS) {
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(1));
            }

            if (!successful_alloc) {
                printf("[UDP] No packet buffer for %u ms at packet %u\r\n", PACKET_BUFFER_WAIT_MAX_MS, i);
                problems.too_slow++;
                netbuf_delete(outbuf);
                send_ok = false;
                break;
            }
            pkt->frame_nmbr  = frame_number;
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
        }

        if (send_ok) {
            frames_sent++;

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
    }
}

int32_t mjpegstreamer_init(void)
{
    if (xTaskCreate(mjpegstreamer_task, "mjpegstreamer", MJPEG_SERVER_STACK_SIZE,
                    NULL, TASK_PRIORITY_MJPEGSTREAMER, &mjpegstreamer_task_handle) != pdPASS) {
        CONSOLE_ERROR(STREAM, "Failed to create the streamer task");
        return -1;
    }
    return 0;
}

mjpegstreamer_state_t mjpegstreamer_get_state(void)
{
    return s_state;
}

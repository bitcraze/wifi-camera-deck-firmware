#include "mjpegstreamer.h"
#include "app_config.h"
#include "network.h"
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

/* Longest wait for one packet buffer before a frame is given up. A limit on the whole frame would
 * cut off frames that a weak link is still sending. */
#define PACKET_BUFFER_WAIT_MAX_MS 1000U

/* The stream takes a packet buffer only while this much packet memory is free. Without it a stream
 * that is faster than the WiFi takes all of it, and other traffic, such as ping replies, gets lost. */
#define PACKET_MEMORY_RESERVE (8U * 1024U)

/* Packets sent in a row at the raised priority. Then the stream sleeps for a moment, so that the UART
 * link does not have to wait for a whole frame. */
#define PACKET_BURST_MAX 16U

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

/* How often the task waiting for a client wakes up to check that the network is still up. */
#define MJPEGSTREAMER_CLIENT_WAIT_CHECK_MS 500u

/* How often the STATS line and the problem summary are printed. */
#define MJPEGSTREAMER_REPORT_INTERVAL_MS 60000u

/* Counted since boot and never reset, so that every client reading them sees the same counts. Only
 * the streamer task writes them, so they need no lock. */
static uint32_t s_frames_sent;
static uint32_t s_frames_dropped_no_memory;    /* no buffer for a packet */
static uint32_t s_frames_dropped_link_stalled; /* no buffer for a packet in time */
static uint32_t s_frames_dropped_send_error;
static uint32_t s_frames_dropped_invalid;

typedef struct {
    uint32_t no_memory;
    uint32_t link_stalled;
    uint32_t send_error;
    uint32_t invalid;
} stream_drops_t;

/* These problems can repeat at a high rate, so they are summed up in one line instead of one line
 * each. */
static void report_problems(stream_drops_t *reported)
{
    const stream_drops_t now = {
        .no_memory    = s_frames_dropped_no_memory,
        .link_stalled = s_frames_dropped_link_stalled,
        .send_error   = s_frames_dropped_send_error,
        .invalid      = s_frames_dropped_invalid,
    };
    const uint32_t no_memory    = now.no_memory - reported->no_memory;
    const uint32_t link_stalled = now.link_stalled - reported->link_stalled;
    const uint32_t send_error   = now.send_error - reported->send_error;
    const uint32_t invalid      = now.invalid - reported->invalid;
    const uint32_t not_sent     = no_memory + link_stalled + send_error;

    *reported = now;
    if (invalid == 0u && not_sent == 0u) {
        return;
    }
    CONSOLE_WARN(STREAM, "Last %u s: %lu frames not sent (%lu out of memory, %lu link stalled, "
                 "%lu send errors), %lu invalid",
                 (unsigned)(MJPEGSTREAMER_REPORT_INTERVAL_MS / 1000u), (unsigned long)not_sent,
                 (unsigned long)no_memory, (unsigned long)link_stalled, (unsigned long)send_error,
                 (unsigned long)invalid);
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

    printf("[UDP] Waiting for the network to be up...\r\n");
    s_state = MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK;
    while (!network_get_ready()) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    printf("[UDP] Starting UDP server on port %d\r\n", MJPEGSTREAMER_UDP_PORT);

    /* No UDP checksum: it costs a read of every packet, and WiFi already checks each one. */
    conn = netconn_new(NETCONN_UDPNOCHKSUM);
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

    /* Wait until a client sends a packet - used only to discover the destination. A going down
     * network does not wake up the receive, so it times out to check the network. */
    netconn_set_recvtimeout(conn, MJPEGSTREAMER_CLIENT_WAIT_CHECK_MS);
    udp_registration_result_t registration_result;
    while (1) {
        if (!network_get_ready()) {
            CONSOLE_INFO(STREAM, "Network down, waiting for it to be up");
            s_state = MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK;
            while (!network_get_ready()) {
                vTaskDelay(pdMS_TO_TICKS(100));
            }
            CONSOLE_INFO(STREAM, "Waiting for a client on port %d", MJPEGSTREAMER_UDP_PORT);
            s_state = MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT;
        }

        registration_result = udp_registration_receive(conn, &client, &err);
        if (registration_result == UDP_REGISTRATION_RECEIVED) {
            break;
        }
        if (registration_result == UDP_REGISTRATION_ERROR) {
            CONSOLE_ERROR(STREAM, "Stopped, client registration failed (%d)", err);
            s_state = MJPEGSTREAMER_STATE_FAILED;
            netconn_delete(conn);
            vTaskDelete(NULL);
            return;
        }
        /* UDP_REGISTRATION_NONE: timed out, keep waiting */
    }

    CONSOLE_INFO(STREAM, "Streaming to %s:%d", ipaddr_ntoa(&client.addr), client.port);
    camera_set_client_connected(true);
    s_state = MJPEGSTREAMER_STATE_STREAMING;
    udp_registration_enable_polling(conn);

    /* Drain any stale frames accumulated before the client arrived */
    camera_discard_pending_frames();

    uint32_t      last_captured_count = camera_get_total_frames();
    uint32_t      last_sent_count    = s_frames_sent;
    uint64_t      last_fps_time      = qcc74x_mtimer_get_time_ms();
    uint32_t      report_sent_count  = s_frames_sent;
    uint64_t      last_report_time   = last_fps_time;
    stream_drops_t reported_drops    = { 0 };

    uint32_t max_mem_used = 0;
    uint32_t total_frames_captured = 0;

    while (1) {
        total_frames_captured++;
        if (!network_get_ready()) {
            CONSOLE_INFO(STREAM, "Paused, network down");
            camera_set_client_connected(false);
            s_state = MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK;
            while (!network_get_ready()) {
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
            report_stats(s_frames_sent - report_sent_count, (uint32_t)(now - last_report_time));
            report_problems(&reported_drops);
            report_sent_count = s_frames_sent;
            last_report_time  = now;
        }

        uint32_t      frame_len;
        uint32_t      frame_number;
        const int32_t taken = camera_take_frame(http_frame_buf, sizeof(http_frame_buf), &frame_len, &frame_number,
                                                1000);
        if (taken == -EMSGSIZE) {
            printf("[UDP] Invalid frame length: %u\r\n", frame_len);
            s_frames_dropped_invalid++;
            continue;
        }
        if (taken != 0) {
            continue;
        }

        /* Split frame into camera_deck_packet_t UDP datagrams */
        uint32_t total_pkts = (frame_len + CAMERA_DECK_PACKET_PAYLOAD_SIZE - 1U) / CAMERA_DECK_PACKET_PAYLOAD_SIZE;
        bool     send_ok    = true;
        vTaskPrioritySet(NULL, TASK_PRIORITY_MJPEGSTREAMER_SENDING);
        for (uint32_t i = 0; i < total_pkts && send_ok; i++) {
            if (i > 0U && i % PACKET_BURST_MAX == 0U) {
                vTaskDelay(pdMS_TO_TICKS(1));
            }

            uint32_t offset   = i * CAMERA_DECK_PACKET_PAYLOAD_SIZE;
            uint32_t copy_len = frame_len - offset;
            if (copy_len > CAMERA_DECK_PACKET_PAYLOAD_SIZE) {
                copy_len = CAMERA_DECK_PACKET_PAYLOAD_SIZE;
            }

            struct netbuf *outbuf = netbuf_new();
            if (outbuf == NULL) {
                printf("[UDP] netbuf alloc failed at packet %u\r\n", i);
                s_frames_dropped_no_memory++;
                send_ok = false;
                break;
            }

            camera_deck_packet_t *pkt = NULL;
            bool successful_alloc = false;
            const uint64_t wait_start = qcc74x_mtimer_get_time_ms();
            while(1) {
                if (lwip_stats.mem.avail - lwip_stats.mem.used >= PACKET_MEMORY_RESERVE) {
                    pkt = (camera_deck_packet_t *)netbuf_alloc(outbuf, sizeof(camera_deck_packet_t));
                }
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
                s_frames_dropped_link_stalled++;
                netbuf_delete(outbuf);
                send_ok = false;
                break;
            }
            pkt->frame_nmbr  = frame_number;
            pkt->packet_idx  = i;
            pkt->packet_nmbr = total_pkts;
            memcpy(pkt->payload, http_frame_buf + offset, copy_len);
            if (copy_len < CAMERA_DECK_PACKET_PAYLOAD_SIZE) {
                memset(pkt->payload + copy_len, 0, CAMERA_DECK_PACKET_PAYLOAD_SIZE - copy_len);
            }

            err = netconn_sendto(conn, outbuf, &client.addr, client.port);

            netbuf_delete(outbuf);

            if (err != ERR_OK) {
                printf("[UDP] Send failed at packet %u/%u: %d\r\n", i, total_pkts, err);
                s_frames_dropped_send_error++;
                send_ok = false;
            }
        }

        vTaskPrioritySet(NULL, TASK_PRIORITY_MJPEGSTREAMER);

        if (send_ok) {
            s_frames_sent++;

            uint64_t current_time = qcc74x_mtimer_get_time_ms();
            if (current_time - last_fps_time >= 1000) {
                uint32_t total_captured     = camera_get_total_frames();
                uint32_t frames_captured    = total_captured - last_captured_count;
                uint32_t frames_sent_period = s_frames_sent - last_sent_count;
                uint32_t elapsed_ms         = (uint32_t)(current_time - last_fps_time);

                if (elapsed_ms > 0) {
                    float capture_fps = (float)frames_captured * 1000.0f / (float)elapsed_ms;
                    float sent_fps    = (float)frames_sent_period * 1000.0f / (float)elapsed_ms;
                    printf("[CAMERA] Capture FPS: %.2f | Sent FPS: %.2f (total captured: %d, total sent: %d, max mem used: %lu, avail: %lu)\r\n",
                           capture_fps, sent_fps, total_captured, s_frames_sent, max_mem_used, lwip_stats.mem.avail);
                }

                last_captured_count = total_captured;
                last_sent_count     = s_frames_sent;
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

int32_t mjpegstreamer_get_counts(mjpegstreamer_counts_t *counts)
{
    if (counts == NULL) {
        return -EINVAL;
    }
    counts->sent                 = s_frames_sent;
    counts->dropped_no_memory    = s_frames_dropped_no_memory;
    counts->dropped_link_stalled = s_frames_dropped_link_stalled;
    counts->dropped_send_error   = s_frames_dropped_send_error;
    counts->dropped_invalid      = s_frames_dropped_invalid;
    return 0;
}

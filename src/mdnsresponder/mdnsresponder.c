#include "mdnsresponder.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include <lwip/api.h>
#include <lwip/netif.h>

#include "app_config.h"
#include "mdnsmessage.h"
#include "mjpegstreamer.h"
#include "wifi.h"

/*
 * Leaves out probing for and resolving name conflicts (RFC 6762 sections 8.1
 * and 9), as the name comes from the MAC address, and the random 20-120 ms
 * delay before answers that other responders may also give (section 6).
 */

#define MDNSRESPONDER_STACK_SIZE (1024)

/* The host label ends with the last three bytes of the MAC address */
#define MDNSRESPONDER_MAC_ID_OFFSET 3U

/* RFC 6762 section 8.3: at least two announcements, one second apart */
#define MDNSRESPONDER_ANNOUNCE_COUNT 2U
#define MDNSRESPONDER_ANNOUNCE_INTERVAL_MS 1000U
/*
 * RFC 6762 section 6 multicasts a record at most once a second. WiFi access
 * points hold multicast until the next DTIM beacon, often a few hundred ms
 * away, so a querier's retry one second after a lost answer can arrive well
 * under a second after it. Half a second still stops floods but lets those
 * retries through.
 */
#define MDNSRESPONDER_MULTICAST_INTERVAL_MS 500U
/* The MJPEG streamer keeps the lwIP heap close to full, so wait a while for room */
#define MDNSRESPONDER_ALLOC_TIMEOUT_MS 200U

#define MDNSRESPONDER_RX_BUFFER_SIZE 1500U
#define MDNSRESPONDER_TX_BUFFER_SIZE 512U

static mdnsmessage_host_t s_host;
static ip4_addr_t s_address;
static ip_addr_t s_group;
static uint32_t s_multicast_records;
static TickType_t s_last_multicast[MDNSMESSAGE_RECORD_COUNT];
static uint8_t s_rx_buffer[MDNSRESPONDER_RX_BUFFER_SIZE];
static uint8_t s_tx_buffer[MDNSRESPONDER_TX_BUFFER_SIZE];

/* RFC 6762 section 11: unicast only goes back to the local link */
static bool on_local_link(const struct netif *netif, const ip_addr_t *address)
{
    const ip4_addr_t *address4 = ip_2_ip4(address);

    return IP_IS_V4(address) &&
           (ip4_addr_net_eq(address4, netif_ip4_addr(netif), netif_ip4_netmask(netif)) ||
            ip4_addr_islinklocal(address4));
}

static uint32_t recently_multicast(void)
{
    const TickType_t now = xTaskGetTickCount();
    uint32_t records = 0U;

    for (uint32_t i = 0U; i < MDNSMESSAGE_RECORD_COUNT; i++) {
        if ((s_multicast_records & (1UL << i)) != 0U &&
            now - s_last_multicast[i] < pdMS_TO_TICKS(MDNSRESPONDER_MULTICAST_INTERVAL_MS)) {
            records |= 1UL << i;
        }
    }
    return records;
}

static void set_multicast(uint32_t records)
{
    const TickType_t now = xTaskGetTickCount();

    for (uint32_t i = 0U; i < MDNSMESSAGE_RECORD_COUNT; i++) {
        if ((records & (1UL << i)) != 0U) {
            s_last_multicast[i] = now;
        }
    }
    s_multicast_records |= records;
}

static bool send_packet(struct netconn *conn, const uint8_t *data, size_t len,
                        const ip_addr_t *address, uint16_t port)
{
    struct netbuf *buf = netbuf_new();
    if (buf == NULL) {
        printf("[MDNSRESPONDER] No netbuf for a response\r\n");
        return false;
    }

    const TickType_t start = xTaskGetTickCount();
    void *payload = netbuf_alloc(buf, (u16_t)len);
    while (payload == NULL &&
           xTaskGetTickCount() - start < pdMS_TO_TICKS(MDNSRESPONDER_ALLOC_TIMEOUT_MS)) {
        vTaskDelay(pdMS_TO_TICKS(1));
        payload = netbuf_alloc(buf, (u16_t)len);
    }

    err_t err = ERR_MEM;
    if (payload != NULL) {
        memcpy(payload, data, len);
        err = netconn_sendto(conn, buf, address, port);
    }
    netbuf_delete(buf);

    if (err != ERR_OK) {
        printf("[MDNSRESPONDER] Response not sent: %d\r\n", err);
        return false;
    }
    return true;
}

/*
 * Sends the records to the mDNS group or, with an address, back to a querier.
 * A legacy response also repeats the query's ID and questions.
 */
static void send_response(struct netconn *conn, uint32_t answers, uint32_t additionals,
                          const uint8_t *legacy_query, size_t legacy_questions_end,
                          const ip_addr_t *address, uint16_t port)
{
    const size_t len = mdnsmessage_write_response(&s_host, answers, additionals, legacy_query,
                                                  legacy_questions_end, s_tx_buffer,
                                                  sizeof(s_tx_buffer));
    if (len == 0U) {
        printf("[MDNSRESPONDER] Response larger than %u bytes, dropped\r\n",
               (unsigned int)sizeof(s_tx_buffer));
        return;
    }

    if (address == NULL) {
        if (send_packet(conn, s_tx_buffer, len, &s_group, MDNSMESSAGE_PORT)) {
            set_multicast(answers | additionals);
        }
    } else {
        send_packet(conn, s_tx_buffer, len, address, port);
    }
}

static void handle_query(struct netconn *conn, const struct netif *netif, const uint8_t *message,
                         size_t message_len, const ip_addr_t *address, uint16_t port)
{
    mdnsmessage_query_t query;

    if (!mdnsmessage_read_query(&s_host, message, message_len, &query)) {
        return;
    }

    /* A querier not on the mDNS port is a plain DNS resolver (RFC 6762 section 6.7) */
    const bool legacy = port != MDNSMESSAGE_PORT;
    if (legacy || query.unicast) {
        if (on_local_link(netif, address)) {
            send_response(conn, query.answers, query.additionals, legacy ? message : NULL,
                          query.questions_end, address, port);
        }
        return;
    }

    const uint32_t recent = recently_multicast();
    if ((query.answers & ~recent) != 0U) {
        send_response(conn, query.answers & ~recent, query.additionals & ~recent, NULL, 0U,
                      NULL, 0U);
    }
}

static void mdnsresponder_task(void *arg)
{
    (void)arg;

    while (!wifi_get_network_ready()) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    const struct netif *netif = wifi_get_netif();
    if (netif == NULL) {
        printf("[MDNSRESPONDER] No WiFi interface\r\n");
        vTaskDelete(NULL);
        return;
    }
    mdnsmessage_host_init(&s_host, &netif->hwaddr[MDNSRESPONDER_MAC_ID_OFFSET],
                          MJPEGSTREAMER_UDP_PORT);

    struct netconn *conn = netconn_new(NETCONN_UDP);
    if (conn == NULL) {
        printf("[MDNSRESPONDER] Failed to create netconn\r\n");
        vTaskDelete(NULL);
        return;
    }
    err_t err = netconn_bind(conn, IP_ADDR_ANY, MDNSMESSAGE_PORT);
    if (err != ERR_OK) {
        printf("[MDNSRESPONDER] Failed to bind to port %u: %d\r\n", MDNSMESSAGE_PORT, err);
        netconn_delete(conn);
        vTaskDelete(NULL);
        return;
    }
#if LWIP_IGMP
    /* Built without IGMP, lwIP takes in all multicast. With it the group must be joined. */
    netconn_join_leave_group(conn, &s_group, IP_ADDR_ANY, NETCONN_JOIN);
#endif
    /* Wake up for the announcements when no queries come in */
    netconn_set_recvtimeout(conn, MDNSRESPONDER_ANNOUNCE_INTERVAL_MS);

    uint32_t announcements_left = 0U;
    TickType_t last_announcement = 0;

    while (1) {
        if (!wifi_get_network_ready()) {
            /* Announce again on reconnecting, even at the same address */
            ip4_addr_set_zero(&s_address);
            announcements_left = 0U;
        } else if (!ip4_addr_isany(netif_ip4_addr(netif)) &&
                   !ip4_addr_eq(netif_ip4_addr(netif), &s_address)) {
            char address_text[IP4ADDR_STRLEN_MAX];

            ip4_addr_copy(s_address, *netif_ip4_addr(netif));
            memcpy(s_host.address, &s_address.addr, sizeof(s_host.address));
            announcements_left = MDNSRESPONDER_ANNOUNCE_COUNT;
            printf("[MDNSRESPONDER] Answering as %s at %s\r\n", s_host.host_name,
                   ip4addr_ntoa_r(&s_address, address_text, sizeof(address_text)));
        }

        const TickType_t now = xTaskGetTickCount();
        if (announcements_left > 0U &&
            (announcements_left == MDNSRESPONDER_ANNOUNCE_COUNT ||
             now - last_announcement >= pdMS_TO_TICKS(MDNSRESPONDER_ANNOUNCE_INTERVAL_MS))) {
            send_response(conn, MDNSMESSAGE_ANNOUNCED, 0U, NULL, 0U, NULL, 0U);
            last_announcement = now;
            announcements_left--;
        }

        struct netbuf *inbuf = NULL;
        err = netconn_recv(conn, &inbuf);
        if (err == ERR_OK && inbuf != NULL) {
            const u16_t len = netbuf_copy(inbuf, s_rx_buffer, sizeof(s_rx_buffer));
            const ip_addr_t from = *netbuf_fromaddr(inbuf);
            const u16_t port = netbuf_fromport(inbuf);
            netbuf_delete(inbuf);

            if (!ip4_addr_isany_val(s_address)) {
                handle_query(conn, netif, s_rx_buffer, len, &from, port);
            }
        } else if (err != ERR_TIMEOUT && err != ERR_WOULDBLOCK) {
            printf("[MDNSRESPONDER] Receive failed: %d\r\n", err);
            vTaskDelay(pdMS_TO_TICKS(MDNSRESPONDER_ANNOUNCE_INTERVAL_MS));
        }
    }
}

void mdnsresponder_init(void)
{
    IP_ADDR4(&s_group, 224, 0, 0, 251);
    ip4_addr_set_zero(&s_address);
}

void mdnsresponder_start(void)
{
    if (xTaskCreate(mdnsresponder_task, "mdnsresponder", MDNSRESPONDER_STACK_SIZE, NULL,
                    TASK_PRIORITY_MDNSRESPONDER, NULL) != pdPASS) {
        printf("Failed to create mdnsresponder task!\r\n");
        while (1) {
        }
    }
}

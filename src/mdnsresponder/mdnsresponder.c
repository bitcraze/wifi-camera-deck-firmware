#include "mdnsresponder.h"

#include <ctype.h>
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
#include "mjpegstreamer.h"
#include "wifi.h"

#define MDNSRESPONDER_STACK_SIZE (1024)

#define MDNSRESPONDER_PORT 5353
#define MDNSRESPONDER_HOST_PREFIX "bccam-"
#define MDNSRESPONDER_DOMAIN "local"
#define MDNSRESPONDER_SERVICE_NAME "_bccam._udp." MDNSRESPONDER_DOMAIN
#define MDNSRESPONDER_SERVICES_NAME "_services._dns-sd._udp." MDNSRESPONDER_DOMAIN
/* Host label: the prefix and the last three bytes of the MAC address in hex */
#define MDNSRESPONDER_LABEL_EXAMPLE MDNSRESPONDER_HOST_PREFIX "xxxxxx"
#define MDNSRESPONDER_MAC_SUFFIX_OFFSET 3U

/* RFC 6762 section 10: 120 s for records with a host name, 75 min otherwise */
#define MDNSRESPONDER_HOST_TTL 120U
#define MDNSRESPONDER_SERVICE_TTL 4500U
/* RFC 6762 section 6.7: at most 10 s in answers to legacy unicast queries */
#define MDNSRESPONDER_LEGACY_TTL 10U

/* RFC 6762 section 8.3: at least two announcements, one second apart */
#define MDNSRESPONDER_ANNOUNCE_COUNT 2U
#define MDNSRESPONDER_ANNOUNCE_INTERVAL_MS 1000U

#define MDNSRESPONDER_RX_BUFFER_SIZE 1500U
#define MDNSRESPONDER_TX_BUFFER_SIZE 512U

#define DNS_HEADER_SIZE 12U
#define DNS_QUESTION_FIELDS_SIZE 4U
#define DNS_FLAG_RESPONSE 0x8000U
#define DNS_FLAG_AUTHORITATIVE 0x0400U
#define DNS_OPCODE_MASK 0x7800U
#define DNS_TYPE_A 1U
#define DNS_TYPE_PTR 12U
#define DNS_TYPE_TXT 16U
#define DNS_TYPE_SRV 33U
#define DNS_TYPE_ANY 255U
#define DNS_CLASS_IN 1U
#define DNS_CLASS_ANY 255U
/* Top class bit: unicast response wanted in questions, cache flush in records */
#define DNS_CLASS_FLAG 0x8000U
#define DNS_POINTER 0xC0U
#define DNS_MAX_POINTERS 16U
#define DNS_MAX_LABEL_LEN 63U
#define DNS_MAX_NAME_LEN 255U
#define DNS_IPV4_LEN 4U

typedef enum {
    RECORD_A            = 1U << 0,
    RECORD_SERVICE_PTR  = 1U << 1,
    RECORD_SRV          = 1U << 2,
    RECORD_TXT          = 1U << 3,
    RECORD_SERVICES_PTR = 1U << 4,
} record_t;

#define RECORD_ALL (RECORD_A | RECORD_SERVICE_PTR | RECORD_SRV | RECORD_TXT | RECORD_SERVICES_PTR)

typedef struct {
    uint8_t *data;
    size_t size;
    size_t len;
    bool overflow;
} writer_t;

/* Order of the records in a response */
static const record_t s_records[] = {
    RECORD_SERVICES_PTR, RECORD_SERVICE_PTR, RECORD_SRV, RECORD_TXT, RECORD_A,
};

static char s_host_name[sizeof(MDNSRESPONDER_LABEL_EXAMPLE "." MDNSRESPONDER_DOMAIN)];
static char s_instance_name[sizeof(MDNSRESPONDER_LABEL_EXAMPLE "." MDNSRESPONDER_SERVICE_NAME)];
static ip4_addr_t s_address;
static ip_addr_t s_group;
static uint8_t s_rx_buffer[MDNSRESPONDER_RX_BUFFER_SIZE];
static uint8_t s_tx_buffer[MDNSRESPONDER_TX_BUFFER_SIZE];

static uint16_t read_u16(const uint8_t *data)
{
    return (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
}

/*
 * Reads the possibly compressed name at *offset as lowercase dotted text and
 * moves *offset past it
 */
static bool read_name(const uint8_t *message, size_t message_len, size_t *offset,
                      char *name, size_t name_size)
{
    size_t position = *offset;
    size_t name_len = 0;
    size_t pointers = 0;
    bool jumped = false;

    while (true) {
        if (position >= message_len) {
            return false;
        }

        const uint8_t label_len = message[position];
        if ((label_len & DNS_POINTER) == DNS_POINTER) {
            if (position + 1U >= message_len || ++pointers > DNS_MAX_POINTERS) {
                return false;
            }
            if (!jumped) {
                *offset = position + 2U;
                jumped = true;
            }
            position = ((size_t)(label_len & ~DNS_POINTER) << 8) | message[position + 1U];
            continue;
        }

        if (label_len > DNS_MAX_LABEL_LEN) {
            return false;
        }
        position++;
        if (label_len == 0U) {
            break;
        }
        /* Room for a separator, the label and the terminator */
        if (label_len > message_len - position || name_len + 1U + label_len >= name_size) {
            return false;
        }

        if (name_len > 0U) {
            name[name_len++] = '.';
        }
        for (size_t i = 0; i < label_len; i++) {
            name[name_len++] = (char)tolower(message[position + i]);
        }
        position += label_len;
    }

    name[name_len] = '\0';
    if (!jumped) {
        *offset = position;
    }
    return true;
}

static void put_bytes(writer_t *writer, const void *data, size_t len)
{
    if (writer->overflow || len > writer->size - writer->len) {
        writer->overflow = true;
        return;
    }

    memcpy(&writer->data[writer->len], data, len);
    writer->len += len;
}

static void put_u8(writer_t *writer, uint8_t value)
{
    put_bytes(writer, &value, sizeof(value));
}

static void put_u16(writer_t *writer, uint16_t value)
{
    const uint8_t bytes[] = { (uint8_t)(value >> 8), (uint8_t)value };

    put_bytes(writer, bytes, sizeof(bytes));
}

static void put_u32(writer_t *writer, uint32_t value)
{
    put_u16(writer, (uint16_t)(value >> 16));
    put_u16(writer, (uint16_t)value);
}

/* Writes dotted text as uncompressed labels, none of them over 63 bytes */
static void put_name(writer_t *writer, const char *name)
{
    while (*name != '\0') {
        const char *dot = strchr(name, '.');
        const size_t label_len = (dot != NULL) ? (size_t)(dot - name) : strlen(name);

        put_u8(writer, (uint8_t)label_len);
        put_bytes(writer, name, label_len);
        name += label_len;
        if (*name == '.') {
            name++;
        }
    }
    put_u8(writer, 0U);
}

/* Writes a record up to its data, returns where its data length goes */
static size_t put_record_header(writer_t *writer, const char *name, uint16_t type,
                                bool unique, uint32_t ttl, bool legacy)
{
    uint16_t dns_class = DNS_CLASS_IN;

    /* Legacy resolvers know neither the cache flush bit nor long TTLs */
    if (legacy) {
        ttl = (ttl < MDNSRESPONDER_LEGACY_TTL) ? ttl : MDNSRESPONDER_LEGACY_TTL;
    } else if (unique) {
        dns_class |= DNS_CLASS_FLAG;
    }

    put_name(writer, name);
    put_u16(writer, type);
    put_u16(writer, dns_class);
    put_u32(writer, ttl);

    const size_t data_len_offset = writer->len;
    put_u16(writer, 0U);
    return data_len_offset;
}

static void put_record(writer_t *writer, record_t record, bool legacy)
{
    size_t data_len_offset;

    switch (record) {
        case RECORD_A: {
            data_len_offset = put_record_header(writer, s_host_name, DNS_TYPE_A, true,
                                                MDNSRESPONDER_HOST_TTL, legacy);
            /* Already in network byte order */
            put_bytes(writer, &s_address.addr, DNS_IPV4_LEN);
        } break;
        case RECORD_SERVICE_PTR: {
            data_len_offset = put_record_header(writer, MDNSRESPONDER_SERVICE_NAME, DNS_TYPE_PTR,
                                                false, MDNSRESPONDER_SERVICE_TTL, legacy);
            put_name(writer, s_instance_name);
        } break;
        case RECORD_SRV: {
            data_len_offset = put_record_header(writer, s_instance_name, DNS_TYPE_SRV, true,
                                                MDNSRESPONDER_HOST_TTL, legacy);
            put_u16(writer, 0U); /* Priority */
            put_u16(writer, 0U); /* Weight */
            put_u16(writer, MJPEGSTREAMER_UDP_PORT);
            put_name(writer, s_host_name);
        } break;
        case RECORD_TXT: {
            data_len_offset = put_record_header(writer, s_instance_name, DNS_TYPE_TXT, true,
                                                MDNSRESPONDER_SERVICE_TTL, legacy);
            /* No keys, which RFC 6763 section 6.1 spells as one empty string */
            put_u8(writer, 0U);
        } break;
        case RECORD_SERVICES_PTR: {
            data_len_offset = put_record_header(writer, MDNSRESPONDER_SERVICES_NAME, DNS_TYPE_PTR,
                                                false, MDNSRESPONDER_SERVICE_TTL, legacy);
            put_name(writer, MDNSRESPONDER_SERVICE_NAME);
        } break;
        default: {
            return;
        }
    }

    if (!writer->overflow) {
        const size_t data_len = writer->len - data_len_offset - sizeof(uint16_t);
        writer->data[data_len_offset] = (uint8_t)(data_len >> 8);
        writer->data[data_len_offset + 1U] = (uint8_t)data_len;
    }
}

static uint16_t count_records(uint32_t records)
{
    uint16_t count = 0U;

    for (size_t i = 0; i < sizeof(s_records) / sizeof(s_records[0]); i++) {
        if ((records & s_records[i]) != 0U) {
            count++;
        }
    }
    return count;
}

/*
 * Sends the records to the mDNS group, or for a legacy query (one not from
 * port 5353) back to the sender with the query's ID and questions
 */
static void send_response(struct netconn *conn, uint16_t id, uint32_t answers,
                          uint32_t additionals, const uint8_t *questions, size_t questions_len,
                          uint16_t question_count, const ip_addr_t *address, uint16_t port)
{
    const bool legacy = port != MDNSRESPONDER_PORT;
    writer_t writer = {
        .data = s_tx_buffer,
        .size = sizeof(s_tx_buffer),
        .len = 0U,
        .overflow = false,
    };

    put_u16(&writer, legacy ? id : 0U);
    put_u16(&writer, DNS_FLAG_RESPONSE | DNS_FLAG_AUTHORITATIVE);
    put_u16(&writer, legacy ? question_count : 0U);
    put_u16(&writer, count_records(answers));
    put_u16(&writer, 0U);
    put_u16(&writer, count_records(additionals));
    if (legacy) {
        /* At the same offset as in the query, so compressed names still point right */
        put_bytes(&writer, questions, questions_len);
    }
    for (size_t i = 0; i < sizeof(s_records) / sizeof(s_records[0]); i++) {
        if ((answers & s_records[i]) != 0U) {
            put_record(&writer, s_records[i], legacy);
        }
    }
    for (size_t i = 0; i < sizeof(s_records) / sizeof(s_records[0]); i++) {
        if ((additionals & s_records[i]) != 0U) {
            put_record(&writer, s_records[i], legacy);
        }
    }

    if (writer.overflow) {
        printf("[MDNSRESPONDER] Response larger than %u bytes, dropped\r\n",
               (unsigned int)sizeof(s_tx_buffer));
        return;
    }

    struct netbuf *buf = netbuf_new();
    if (buf == NULL) {
        return;
    }
    void *payload = netbuf_alloc(buf, (u16_t)writer.len);
    if (payload != NULL) {
        memcpy(payload, writer.data, writer.len);
        netconn_sendto(conn, buf, legacy ? address : &s_group,
                       legacy ? port : MDNSRESPONDER_PORT);
    }
    netbuf_delete(buf);
}

static uint32_t match_question(const char *name, uint16_t type)
{
    const bool any = type == DNS_TYPE_ANY;
    uint32_t records = 0U;

    if (strcmp(name, s_host_name) == 0 && (any || type == DNS_TYPE_A)) {
        records |= RECORD_A;
    }
    if (strcmp(name, MDNSRESPONDER_SERVICE_NAME) == 0 && (any || type == DNS_TYPE_PTR)) {
        records |= RECORD_SERVICE_PTR;
    }
    if (strcmp(name, s_instance_name) == 0) {
        if (any || type == DNS_TYPE_SRV) {
            records |= RECORD_SRV;
        }
        if (any || type == DNS_TYPE_TXT) {
            records |= RECORD_TXT;
        }
    }
    if (strcmp(name, MDNSRESPONDER_SERVICES_NAME) == 0 && (any || type == DNS_TYPE_PTR)) {
        records |= RECORD_SERVICES_PTR;
    }
    return records;
}

static void handle_query(struct netconn *conn, const uint8_t *message, size_t message_len,
                         const ip_addr_t *address, uint16_t port)
{
    char name[DNS_MAX_NAME_LEN + 1U];

    if (message_len < DNS_HEADER_SIZE) {
        return;
    }
    const uint16_t flags = read_u16(&message[2]);
    if ((flags & (DNS_FLAG_RESPONSE | DNS_OPCODE_MASK)) != 0U) {
        return;
    }

    const uint16_t question_count = read_u16(&message[4]);
    uint32_t answers = 0U;
    size_t offset = DNS_HEADER_SIZE;
    for (uint16_t i = 0U; i < question_count; i++) {
        if (!read_name(message, message_len, &offset, name, sizeof(name)) ||
            message_len - offset < DNS_QUESTION_FIELDS_SIZE) {
            return;
        }
        const uint16_t type = read_u16(&message[offset]);
        const uint16_t dns_class = (uint16_t)(read_u16(&message[offset + 2U]) & ~DNS_CLASS_FLAG);
        offset += DNS_QUESTION_FIELDS_SIZE;

        if (dns_class == DNS_CLASS_IN || dns_class == DNS_CLASS_ANY) {
            answers |= match_question(name, type);
        }
    }
    if (answers == 0U) {
        return;
    }

    /* What the asker will look up next (RFC 6763 section 12) */
    uint32_t additionals = 0U;
    if ((answers & RECORD_SERVICE_PTR) != 0U) {
        additionals |= RECORD_SRV | RECORD_TXT | RECORD_A;
    }
    if ((answers & RECORD_SRV) != 0U) {
        additionals |= RECORD_A;
    }
    additionals &= ~answers;

    send_response(conn, read_u16(&message[0]), answers, additionals, &message[DNS_HEADER_SIZE],
                  offset - DNS_HEADER_SIZE, question_count, address, port);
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

    char label[sizeof(MDNSRESPONDER_LABEL_EXAMPLE)];
    snprintf(label, sizeof(label), MDNSRESPONDER_HOST_PREFIX "%02x%02x%02x",
             netif->hwaddr[MDNSRESPONDER_MAC_SUFFIX_OFFSET],
             netif->hwaddr[MDNSRESPONDER_MAC_SUFFIX_OFFSET + 1U],
             netif->hwaddr[MDNSRESPONDER_MAC_SUFFIX_OFFSET + 2U]);
    snprintf(s_host_name, sizeof(s_host_name), "%s.%s", label, MDNSRESPONDER_DOMAIN);
    snprintf(s_instance_name, sizeof(s_instance_name), "%s.%s", label, MDNSRESPONDER_SERVICE_NAME);

    struct netconn *conn = netconn_new(NETCONN_UDP);
    if (conn == NULL) {
        printf("[MDNSRESPONDER] Failed to create netconn\r\n");
        vTaskDelete(NULL);
        return;
    }
    err_t err = netconn_bind(conn, IP_ADDR_ANY, MDNSRESPONDER_PORT);
    if (err != ERR_OK) {
        printf("[MDNSRESPONDER] Failed to bind to port %d: %d\r\n", MDNSRESPONDER_PORT, err);
        netconn_delete(conn);
        vTaskDelete(NULL);
        return;
    }
    /* Wake up for the announcements when no queries come in */
    netconn_set_recvtimeout(conn, MDNSRESPONDER_ANNOUNCE_INTERVAL_MS);

    uint32_t announcements_left = 0U;
    TickType_t last_announcement = 0;

    while (1) {
        /* Announce at start and whenever DHCP hands out another address */
        const ip4_addr_t *address = netif_ip4_addr(netif);
        if (!ip4_addr_isany(address) && !ip4_addr_eq(address, &s_address)) {
            ip4_addr_copy(s_address, *address);
            announcements_left = MDNSRESPONDER_ANNOUNCE_COUNT;
            printf("[MDNSRESPONDER] Answering as %s at %s\r\n", s_host_name, ip4addr_ntoa(&s_address));
        }

        const TickType_t now = xTaskGetTickCount();
        if (announcements_left > 0U &&
            (announcements_left == MDNSRESPONDER_ANNOUNCE_COUNT ||
             now - last_announcement >= pdMS_TO_TICKS(MDNSRESPONDER_ANNOUNCE_INTERVAL_MS))) {
            send_response(conn, 0U, RECORD_ALL, 0U, NULL, 0U, 0U, &s_group, MDNSRESPONDER_PORT);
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
                handle_query(conn, s_rx_buffer, len, &from, port);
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

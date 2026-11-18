#pragma once

/*
 * mDNS (RFC 6762) and DNS-SD (RFC 6763) messages for the deck's own records:
 * reads queries and writes responses, without touching the network
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MDNSMESSAGE_PORT 5353U
#define MDNSMESSAGE_HOST_PREFIX "bccam-"
#define MDNSMESSAGE_DOMAIN "local"
#define MDNSMESSAGE_SERVICE_NAME "_bccam._udp." MDNSMESSAGE_DOMAIN
#define MDNSMESSAGE_SERVICES_NAME "_services._dns-sd._udp." MDNSMESSAGE_DOMAIN
/* Host label: the prefix and three ID bytes in hex */
#define MDNSMESSAGE_LABEL_EXAMPLE MDNSMESSAGE_HOST_PREFIX "xxxxxx"
#define MDNSMESSAGE_ID_SIZE 3U
#define MDNSMESSAGE_IPV4_SIZE 4U

/* The deck's records, one bit each, in the order they go in a response */
typedef enum {
    MDNSMESSAGE_SERVICES_PTR  = 1U << 0, /* Service type enumeration */
    MDNSMESSAGE_SERVICE_PTR   = 1U << 1,
    MDNSMESSAGE_SRV           = 1U << 2,
    MDNSMESSAGE_TXT           = 1U << 3,
    MDNSMESSAGE_A             = 1U << 4,
    MDNSMESSAGE_HOST_NSEC     = 1U << 5, /* The host name has no other records, such as AAAA */
    MDNSMESSAGE_INSTANCE_NSEC = 1U << 6, /* The instance name has no other records */
} mdnsmessage_record_t;

#define MDNSMESSAGE_RECORD_COUNT 7U
/* The NSEC records only go out when they answer something */
#define MDNSMESSAGE_ANNOUNCED (MDNSMESSAGE_SERVICES_PTR | MDNSMESSAGE_SERVICE_PTR | \
                               MDNSMESSAGE_SRV | MDNSMESSAGE_TXT | MDNSMESSAGE_A)

typedef struct {
    char host_name[sizeof(MDNSMESSAGE_LABEL_EXAMPLE "." MDNSMESSAGE_DOMAIN)];
    char instance_name[sizeof(MDNSMESSAGE_LABEL_EXAMPLE "." MDNSMESSAGE_SERVICE_NAME)];
    uint8_t address[MDNSMESSAGE_IPV4_SIZE]; /* Network byte order */
    uint16_t service_port;
} mdnsmessage_host_t;

typedef struct {
    uint32_t answers;
    uint32_t additionals;
    /* Every answered question asked for a unicast response (QU) */
    bool unicast;
    /* Offset just past the question section, which a legacy response repeats */
    size_t questions_end;
} mdnsmessage_query_t;

/* Names the host after id, such as the end of its MAC address, with no address yet */
void mdnsmessage_host_init(mdnsmessage_host_t *host, const uint8_t id[MDNSMESSAGE_ID_SIZE],
                           uint16_t service_port);

/*
 * Reads a query into the records that answer it and the ones the asker will
 * want next, less the ones it already knows. False if the message is not a
 * well formed query or nothing in it is for this host.
 */
bool mdnsmessage_read_query(const mdnsmessage_host_t *host, const uint8_t *message,
                            size_t message_len, mdnsmessage_query_t *query);

/*
 * Writes a response with the records and returns its length, or 0 if it does
 * not fit. For a legacy response (RFC 6762 section 6.7), to a querier not on
 * port 5353, pass the query and its questions_end to repeat its ID and
 * questions; pass NULL otherwise.
 */
size_t mdnsmessage_write_response(const mdnsmessage_host_t *host, uint32_t answers,
                                  uint32_t additionals, const uint8_t *legacy_query,
                                  size_t legacy_questions_end, uint8_t *response,
                                  size_t response_size);

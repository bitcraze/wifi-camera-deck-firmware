#pragma once

/*
 * DHCP server messages (RFC 2131, options of RFC 2132) and leases: reads a
 * client's request, keeps the lease table, and writes the reply, without
 * touching the network. The server is authoritative for its subnet: a
 * client that asks for an address it cannot have gets a NAK, so it starts
 * over at once.
 *
 * Addresses are 4 bytes in network byte order, the order of the dotted
 * notation.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DHCPMESSAGE_SERVER_PORT 67u
#define DHCPMESSAGE_CLIENT_PORT 68u
#define DHCPMESSAGE_IPV4_LEN 4u
#define DHCPMESSAGE_MAC_LEN 6u

/* Clients at once. The deck's AP takes 4 stations; the rest of the table
 * remembers the address of the clients that left. */
#define DHCPMESSAGE_LEASE_COUNT 8u
#define DHCPMESSAGE_LEASE_TIME_S 3600u
/* How long an offer holds its address, waiting for the request */
#define DHCPMESSAGE_OFFER_TIME_S 30u

/* Replies are padded to the 300 bytes of a BOOTP message, for old clients. */
#define DHCPMESSAGE_REPLY_LEN 300u

/* The values of option 53 */
typedef enum {
    DHCPMESSAGE_DISCOVER = 1,
    DHCPMESSAGE_OFFER = 2,
    DHCPMESSAGE_REQUEST = 3,
    DHCPMESSAGE_DECLINE = 4,
    DHCPMESSAGE_ACK = 5,
    DHCPMESSAGE_NAK = 6,
    DHCPMESSAGE_RELEASE = 7,
    DHCPMESSAGE_INFORM = 8,
} dhcpmessage_type_t;

typedef struct {
    uint8_t address[DHCPMESSAGE_IPV4_LEN]; /* the server's own */
    uint8_t netmask[DHCPMESSAGE_IPV4_LEN];
    uint8_t router[DHCPMESSAGE_IPV4_LEN]; /* 0.0.0.0: none given */
    uint8_t dns[DHCPMESSAGE_IPV4_LEN];    /* 0.0.0.0: none given */
    uint8_t pool_first[DHCPMESSAGE_IPV4_LEN];
    uint8_t pool_count; /* 1 or more, the server's own address not in it */
} dhcpmessage_config_t;

typedef struct {
    uint8_t mac[DHCPMESSAGE_MAC_LEN]; /* zeros: declined, held by an unknown host */
    uint8_t offset;                   /* the address, from pool_first */
    bool used;                        /* the entry holds an address */
    bool bound;                       /* acknowledged, not only offered */
    uint32_t expires_s;               /* the address is held until then */
} dhcpmessage_lease_t;

typedef struct {
    dhcpmessage_config_t config;
    dhcpmessage_lease_t leases[DHCPMESSAGE_LEASE_COUNT];
} dhcpmessage_server_t;

typedef struct {
    size_t len;                            /* bytes of the reply, 0 for no reply */
    uint8_t type;                          /* a dhcpmessage_type_t */
    uint8_t to[DHCPMESSAGE_IPV4_LEN];      /* where to send it, to port 68 */
    uint8_t address[DHCPMESSAGE_IPV4_LEN]; /* the address given, yiaddr */
    uint8_t mac[DHCPMESSAGE_MAC_LEN];
    bool new_lease;                        /* an ACK of an address the client did not hold */
} dhcpmessage_reply_t;

/**
 * @brief Start a server with no leases.
 */
void dhcpmessage_init(dhcpmessage_server_t *server, const dhcpmessage_config_t *config);

/**
 * @brief Handle one message from a client, and write the reply.
 *
 * Messages that are not DHCP requests from an Ethernet client, and messages
 * through a relay, get no reply.
 *
 * @param now_s A clock in seconds; it may wrap.
 * @param buf   Out: the reply, DHCPMESSAGE_REPLY_LEN bytes, if size allows.
 * @param reply Out: the length of the reply, 0 for none, and where it goes.
 */
void dhcpmessage_handle(dhcpmessage_server_t *server, const uint8_t *request, size_t len,
                        uint32_t now_s, uint8_t *buf, size_t size, dhcpmessage_reply_t *reply);

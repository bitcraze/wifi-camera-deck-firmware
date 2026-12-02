#include "dhcpmessage.h"

#include <string.h>

/* The fixed part of a BOOTP message */
#define OFFSET_OP 0u
#define OFFSET_HTYPE 1u
#define OFFSET_HLEN 2u
#define OFFSET_XID 4u
#define OFFSET_FLAGS 10u
#define OFFSET_CIADDR 12u
#define OFFSET_YIADDR 16u
#define OFFSET_GIADDR 24u
#define OFFSET_CHADDR 28u
#define CHADDR_LEN 16u
#define OFFSET_COOKIE 236u
#define OFFSET_OPTIONS 240u

#define OP_BOOTREQUEST 1u
#define OP_BOOTREPLY 2u
#define HTYPE_ETHERNET 1u

#define OPTION_PAD 0u
#define OPTION_SUBNET_MASK 1u
#define OPTION_ROUTER 3u
#define OPTION_DNS 6u
#define OPTION_REQUESTED_ADDRESS 50u
#define OPTION_LEASE_TIME 51u
#define OPTION_MESSAGE_TYPE 53u
#define OPTION_SERVER_ID 54u
#define OPTION_END 255u

static const uint8_t s_cookie[4] = { 99, 130, 83, 99 };
static const uint8_t s_broadcast[DHCPMESSAGE_IPV4_LEN] = { 255, 255, 255, 255 };

typedef struct {
    const uint8_t *message;
    uint8_t type;
    uint8_t mac[DHCPMESSAGE_MAC_LEN];
    uint8_t ciaddr[DHCPMESSAGE_IPV4_LEN];
    bool has_requested;
    uint8_t requested[DHCPMESSAGE_IPV4_LEN];
    bool has_server_id;
    uint8_t server_id[DHCPMESSAGE_IPV4_LEN];
} request_t;

static uint32_t to_u32(const uint8_t bytes[DHCPMESSAGE_IPV4_LEN])
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) |
           (uint32_t)bytes[3];
}

static void from_u32(uint32_t value, uint8_t bytes[DHCPMESSAGE_IPV4_LEN])
{
    bytes[0] = (uint8_t)(value >> 24);
    bytes[1] = (uint8_t)(value >> 16);
    bytes[2] = (uint8_t)(value >> 8);
    bytes[3] = (uint8_t)value;
}

static bool is_zero(const uint8_t *bytes, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (bytes[i] != 0) {
            return false;
        }
    }
    return true;
}

/* Whether the lease still holds its address at now_s. */
static bool active(const dhcpmessage_lease_t *lease, uint32_t now_s)
{
    return lease->used && (int32_t)(lease->expires_s - now_s) > 0;
}

static void lease_address(const dhcpmessage_server_t *server, const dhcpmessage_lease_t *lease,
                          uint8_t address[DHCPMESSAGE_IPV4_LEN])
{
    from_u32(to_u32(server->config.pool_first) + lease->offset, address);
}

/* The offset of address in the pool, or -1 if it is not in it. */
static int pool_offset(const dhcpmessage_server_t *server, const uint8_t address[DHCPMESSAGE_IPV4_LEN])
{
    const uint32_t value = to_u32(address);
    const uint32_t offset = value - to_u32(server->config.pool_first);

    if (offset >= server->config.pool_count || value == to_u32(server->config.address)) {
        return -1;
    }
    return (int)offset;
}

static dhcpmessage_lease_t *find_mac(dhcpmessage_server_t *server, const uint8_t mac[DHCPMESSAGE_MAC_LEN])
{
    for (size_t i = 0; i < DHCPMESSAGE_LEASE_COUNT; i++) {
        dhcpmessage_lease_t *lease = &server->leases[i];
        if (lease->used && memcmp(lease->mac, mac, DHCPMESSAGE_MAC_LEN) == 0) {
            return lease;
        }
    }
    return NULL;
}

static dhcpmessage_lease_t *find_offset(dhcpmessage_server_t *server, int offset)
{
    for (size_t i = 0; i < DHCPMESSAGE_LEASE_COUNT; i++) {
        dhcpmessage_lease_t *lease = &server->leases[i];
        if (lease->used && lease->offset == offset) {
            return lease;
        }
    }
    return NULL;
}

static dhcpmessage_lease_t *find_unused(dhcpmessage_server_t *server)
{
    for (size_t i = 0; i < DHCPMESSAGE_LEASE_COUNT; i++) {
        if (!server->leases[i].used) {
            return &server->leases[i];
        }
    }
    return NULL;
}

/* The first offset of the pool that no entry holds, or -1. */
static int free_offset(dhcpmessage_server_t *server)
{
    uint8_t address[DHCPMESSAGE_IPV4_LEN];

    for (int offset = 0; offset < server->config.pool_count; offset++) {
        from_u32(to_u32(server->config.pool_first) + (uint32_t)offset, address);
        if (pool_offset(server, address) == offset && find_offset(server, offset) == NULL) {
            return offset;
        }
    }
    return -1;
}

/* Forget the entry that expired first: an address left by a client that
 * went away. false if every entry is active. */
static bool reclaim_oldest(dhcpmessage_server_t *server, uint32_t now_s)
{
    dhcpmessage_lease_t *oldest = NULL;

    for (size_t i = 0; i < DHCPMESSAGE_LEASE_COUNT; i++) {
        dhcpmessage_lease_t *lease = &server->leases[i];
        if (!lease->used || active(lease, now_s)) {
            continue;
        }
        if (oldest == NULL || (int32_t)(lease->expires_s - oldest->expires_s) < 0) {
            oldest = lease;
        }
    }
    if (oldest == NULL) {
        return false;
    }
    oldest->used = false;
    return true;
}

/* Whether offset can go to mac: no other active entry holds it. Forgets an
 * expired entry of another client that holds it. */
static bool take_offset(dhcpmessage_server_t *server, int offset, const uint8_t mac[DHCPMESSAGE_MAC_LEN],
                        uint32_t now_s)
{
    dhcpmessage_lease_t *holder = find_offset(server, offset);

    if (holder == NULL || memcmp(holder->mac, mac, DHCPMESSAGE_MAC_LEN) == 0) {
        return true;
    }
    if (active(holder, now_s)) {
        return false;
    }
    holder->used = false;
    return true;
}

/* A new entry for mac, with the offset wanted if it is not -1, else any
 * free one. NULL if the table or the pool is full of active entries. */
static dhcpmessage_lease_t *new_lease(dhcpmessage_server_t *server, const uint8_t mac[DHCPMESSAGE_MAC_LEN],
                                      int wanted, uint32_t now_s)
{
    if (wanted >= 0 && !take_offset(server, wanted, mac, now_s)) {
        return NULL;
    }
    for (size_t attempt = 0; attempt <= DHCPMESSAGE_LEASE_COUNT; attempt++) {
        dhcpmessage_lease_t *lease = find_unused(server);
        const int offset = wanted >= 0 ? wanted : free_offset(server);
        if (lease != NULL && offset >= 0) {
            memset(lease, 0, sizeof(*lease));
            memcpy(lease->mac, mac, DHCPMESSAGE_MAC_LEN);
            lease->offset = (uint8_t)offset;
            lease->used = true;
            return lease;
        }
        if (!reclaim_oldest(server, now_s)) {
            return NULL;
        }
    }
    return NULL;
}

/* Read the options; true if the message type is found. A truncated option
 * ends the options. */
static bool read_options(const uint8_t *message, size_t len, request_t *request)
{
    size_t i = OFFSET_OPTIONS;

    while (i < len) {
        const uint8_t code = message[i++];
        if (code == OPTION_PAD) {
            continue;
        }
        if (code == OPTION_END || i >= len) {
            break;
        }
        const uint8_t option_len = message[i++];
        if (option_len > len - i) {
            break;
        }
        const uint8_t *value = &message[i];
        i += option_len;
        switch (code) {
        case OPTION_MESSAGE_TYPE:
            if (option_len == 1) {
                request->type = value[0];
            }
            break;
        case OPTION_REQUESTED_ADDRESS:
            if (option_len == DHCPMESSAGE_IPV4_LEN) {
                request->has_requested = true;
                memcpy(request->requested, value, DHCPMESSAGE_IPV4_LEN);
            }
            break;
        case OPTION_SERVER_ID:
            if (option_len == DHCPMESSAGE_IPV4_LEN) {
                request->has_server_id = true;
                memcpy(request->server_id, value, DHCPMESSAGE_IPV4_LEN);
            }
            break;
        default:
            break;
        }
    }
    return request->type != 0;
}

static bool read_request(const uint8_t *message, size_t len, request_t *request)
{
    memset(request, 0, sizeof(*request));
    if (message == NULL || len < OFFSET_OPTIONS || message[OFFSET_OP] != OP_BOOTREQUEST ||
        message[OFFSET_HTYPE] != HTYPE_ETHERNET || message[OFFSET_HLEN] != DHCPMESSAGE_MAC_LEN ||
        memcmp(&message[OFFSET_COOKIE], s_cookie, sizeof(s_cookie)) != 0) {
        return false;
    }
    /* No relay agents: the server only serves its own link. */
    if (!is_zero(&message[OFFSET_GIADDR], DHCPMESSAGE_IPV4_LEN)) {
        return false;
    }
    request->message = message;
    memcpy(request->mac, &message[OFFSET_CHADDR], DHCPMESSAGE_MAC_LEN);
    /* A group address is no client */
    if ((request->mac[0] & 0x01u) != 0 || is_zero(request->mac, DHCPMESSAGE_MAC_LEN)) {
        return false;
    }
    memcpy(request->ciaddr, &message[OFFSET_CIADDR], DHCPMESSAGE_IPV4_LEN);
    return read_options(message, len, request);
}

static uint8_t *put_address_option(uint8_t *p, uint8_t code, const uint8_t address[DHCPMESSAGE_IPV4_LEN])
{
    *p++ = code;
    *p++ = DHCPMESSAGE_IPV4_LEN;
    memcpy(p, address, DHCPMESSAGE_IPV4_LEN);
    return p + DHCPMESSAGE_IPV4_LEN;
}

/* Write a reply of this type. address is the yiaddr, NULL for none. */
static void write_reply(const dhcpmessage_server_t *server, const request_t *request, uint8_t type,
                        const uint8_t *address, uint8_t *buf, size_t size, dhcpmessage_reply_t *reply)
{
    const dhcpmessage_config_t *config = &server->config;

    if (buf == NULL || size < DHCPMESSAGE_REPLY_LEN) {
        return;
    }
    memset(buf, 0, DHCPMESSAGE_REPLY_LEN);
    buf[OFFSET_OP] = OP_BOOTREPLY;
    buf[OFFSET_HTYPE] = HTYPE_ETHERNET;
    buf[OFFSET_HLEN] = DHCPMESSAGE_MAC_LEN;
    memcpy(&buf[OFFSET_XID], &request->message[OFFSET_XID], 4);
    memcpy(&buf[OFFSET_FLAGS], &request->message[OFFSET_FLAGS], 2);
    if (type == DHCPMESSAGE_ACK) {
        memcpy(&buf[OFFSET_CIADDR], request->ciaddr, DHCPMESSAGE_IPV4_LEN);
    }
    if (address != NULL) {
        memcpy(&buf[OFFSET_YIADDR], address, DHCPMESSAGE_IPV4_LEN);
    }
    memcpy(&buf[OFFSET_CHADDR], &request->message[OFFSET_CHADDR], CHADDR_LEN);
    memcpy(&buf[OFFSET_COOKIE], s_cookie, sizeof(s_cookie));

    uint8_t *p = &buf[OFFSET_OPTIONS];
    *p++ = OPTION_MESSAGE_TYPE;
    *p++ = 1;
    *p++ = type;
    p = put_address_option(p, OPTION_SERVER_ID, config->address);
    if (type != DHCPMESSAGE_NAK) {
        if (address != NULL) {
            uint8_t lease_time[4];
            from_u32(DHCPMESSAGE_LEASE_TIME_S, lease_time);
            *p++ = OPTION_LEASE_TIME;
            *p++ = sizeof(lease_time);
            memcpy(p, lease_time, sizeof(lease_time));
            p += sizeof(lease_time);
        }
        p = put_address_option(p, OPTION_SUBNET_MASK, config->netmask);
        if (!is_zero(config->router, DHCPMESSAGE_IPV4_LEN)) {
            p = put_address_option(p, OPTION_ROUTER, config->router);
        }
        if (!is_zero(config->dns, DHCPMESSAGE_IPV4_LEN)) {
            p = put_address_option(p, OPTION_DNS, config->dns);
        }
    }
    *p = OPTION_END;

    reply->len = DHCPMESSAGE_REPLY_LEN;
    reply->type = type;
    /* RFC 2131 4.1: a NAK is broadcast, a client with an address gets the
     * reply there. The others are broadcast too: a client without an
     * address cannot answer ARP. */
    if (type != DHCPMESSAGE_NAK && !is_zero(request->ciaddr, DHCPMESSAGE_IPV4_LEN)) {
        memcpy(reply->to, request->ciaddr, DHCPMESSAGE_IPV4_LEN);
    } else {
        memcpy(reply->to, s_broadcast, DHCPMESSAGE_IPV4_LEN);
    }
    if (address != NULL) {
        memcpy(reply->address, address, DHCPMESSAGE_IPV4_LEN);
    }
    memcpy(reply->mac, request->mac, DHCPMESSAGE_MAC_LEN);
}

static void handle_discover(dhcpmessage_server_t *server, const request_t *request, uint32_t now_s,
                            uint8_t *buf, size_t size, dhcpmessage_reply_t *reply)
{
    uint8_t address[DHCPMESSAGE_IPV4_LEN];
    dhcpmessage_lease_t *lease = find_mac(server, request->mac);

    /* RFC 2131 4.3.1: the client's address, else the one it asks for, else
     * a free one. */
    if (lease == NULL) {
        const int wanted = request->has_requested ? pool_offset(server, request->requested) : -1;
        if (wanted >= 0) {
            lease = new_lease(server, request->mac, wanted, now_s);
        }
        if (lease == NULL) {
            lease = new_lease(server, request->mac, -1, now_s);
        }
        if (lease == NULL) {
            return;
        }
    }
    if (!active(lease, now_s) || !lease->bound) {
        lease->bound = false;
        lease->expires_s = now_s + DHCPMESSAGE_OFFER_TIME_S;
    }
    lease_address(server, lease, address);
    write_reply(server, request, DHCPMESSAGE_OFFER, address, buf, size, reply);
}

static void handle_request(dhcpmessage_server_t *server, const request_t *request, uint32_t now_s,
                           uint8_t *buf, size_t size, dhcpmessage_reply_t *reply)
{
    uint8_t address[DHCPMESSAGE_IPV4_LEN];
    dhcpmessage_lease_t *lease = find_mac(server, request->mac);

    if (request->has_server_id && memcmp(request->server_id, server->config.address, DHCPMESSAGE_IPV4_LEN) != 0) {
        /* The client took the offer of another server. */
        if (lease != NULL && !lease->bound) {
            lease->used = false;
        }
        return;
    }
    /* Selecting and init-reboot: option 50; renewing and rebinding: ciaddr */
    const uint8_t *requested = request->has_requested ? request->requested : request->ciaddr;
    if (is_zero(requested, DHCPMESSAGE_IPV4_LEN)) {
        return;
    }
    const int offset = pool_offset(server, requested);
    bool new_binding = lease == NULL || !lease->bound || !active(lease, now_s);

    if (lease != NULL && offset >= 0 && lease->offset != offset) {
        /* The client asks for another address than the one it held */
        if (take_offset(server, offset, request->mac, now_s)) {
            lease->offset = (uint8_t)offset;
            new_binding = true;
        } else {
            lease = NULL;
        }
    } else if (lease == NULL && offset >= 0) {
        lease = new_lease(server, request->mac, offset, now_s);
    }
    if (lease == NULL || offset < 0) {
        write_reply(server, request, DHCPMESSAGE_NAK, NULL, buf, size, reply);
        return;
    }
    lease->bound = true;
    lease->expires_s = now_s + DHCPMESSAGE_LEASE_TIME_S;
    lease_address(server, lease, address);
    write_reply(server, request, DHCPMESSAGE_ACK, address, buf, size, reply);
    reply->new_lease = new_binding && reply->len > 0;
}

static void handle_decline(dhcpmessage_server_t *server, const request_t *request, uint32_t now_s)
{
    dhcpmessage_lease_t *lease = find_mac(server, request->mac);

    if (lease == NULL || !request->has_requested || pool_offset(server, request->requested) != lease->offset) {
        return;
    }
    /* Another host uses the address: hold it for no client for a while. */
    memset(lease->mac, 0, sizeof(lease->mac));
    lease->bound = false;
    lease->expires_s = now_s + DHCPMESSAGE_LEASE_TIME_S;
}

static void handle_release(dhcpmessage_server_t *server, const request_t *request, uint32_t now_s)
{
    dhcpmessage_lease_t *lease = find_mac(server, request->mac);

    if (lease == NULL || pool_offset(server, request->ciaddr) != lease->offset) {
        return;
    }
    /* Kept, expired, so that the client gets the same address back if it is
     * still free. */
    lease->bound = false;
    lease->expires_s = now_s;
}

void dhcpmessage_init(dhcpmessage_server_t *server, const dhcpmessage_config_t *config)
{
    memset(server, 0, sizeof(*server));
    server->config = *config;
}

void dhcpmessage_handle(dhcpmessage_server_t *server, const uint8_t *request, size_t len,
                        uint32_t now_s, uint8_t *buf, size_t size, dhcpmessage_reply_t *reply)
{
    request_t parsed;

    memset(reply, 0, sizeof(*reply));
    if (!read_request(request, len, &parsed)) {
        return;
    }
    switch (parsed.type) {
    case DHCPMESSAGE_DISCOVER:
        handle_discover(server, &parsed, now_s, buf, size, reply);
        break;
    case DHCPMESSAGE_REQUEST:
        handle_request(server, &parsed, now_s, buf, size, reply);
        break;
    case DHCPMESSAGE_DECLINE:
        handle_decline(server, &parsed, now_s);
        break;
    case DHCPMESSAGE_RELEASE:
        handle_release(server, &parsed, now_s);
        break;
    case DHCPMESSAGE_INFORM:
        /* The client has an address and asks for the rest. */
        if (!is_zero(parsed.ciaddr, DHCPMESSAGE_IPV4_LEN)) {
            write_reply(server, &parsed, DHCPMESSAGE_ACK, NULL, buf, size, reply);
        }
        break;
    default:
        break;
    }
}

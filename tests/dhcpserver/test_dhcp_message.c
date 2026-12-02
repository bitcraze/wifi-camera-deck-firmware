#include "dhcpmessage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures;

#define CHECK(cond_)                                                       \
    do {                                                                   \
        if (!(cond_)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond_);        \
            s_failures++;                                                  \
        }                                                                  \
    } while (0)

#define IP(a_, b_, c_, d_) ((const uint8_t[4]){ (a_), (b_), (c_), (d_) })

#define REQUEST_SIZE 400u
#define T0 0xfffffff0u /* the clock wraps during the tests */

static const uint8_t s_mac_a[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0a };
static const uint8_t s_mac_b[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0b };
static const uint8_t s_mac_c[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x0c };

static dhcpmessage_server_t s_server;
static uint8_t s_buf[DHCPMESSAGE_REPLY_LEN];
static dhcpmessage_reply_t s_reply;

/* A request being built */
typedef struct {
    uint8_t bytes[REQUEST_SIZE];
    size_t len;
} request_t;

static void request_start(request_t *request, uint8_t type, const uint8_t mac[6])
{
    memset(request, 0, sizeof(*request));
    request->bytes[0] = 1; /* BOOTREQUEST */
    request->bytes[1] = 1; /* Ethernet */
    request->bytes[2] = 6;
    request->bytes[4] = 0x12; /* xid */
    request->bytes[5] = 0x34;
    request->bytes[6] = 0x56;
    request->bytes[7] = 0x78;
    request->bytes[10] = 0x80; /* broadcast flag */
    memcpy(&request->bytes[28], mac, 6);
    request->bytes[236] = 99;
    request->bytes[237] = 130;
    request->bytes[238] = 83;
    request->bytes[239] = 99;
    request->bytes[240] = 53;
    request->bytes[241] = 1;
    request->bytes[242] = type;
    request->len = 243;
}

static void request_ciaddr(request_t *request, const uint8_t address[4])
{
    memcpy(&request->bytes[12], address, 4);
}

static void request_option(request_t *request, uint8_t code, const uint8_t *value, uint8_t len)
{
    request->bytes[request->len++] = code;
    request->bytes[request->len++] = len;
    memcpy(&request->bytes[request->len], value, len);
    request->len += len;
}

static void request_end(request_t *request)
{
    request->bytes[request->len++] = 255;
}

static void handle(request_t *request, uint32_t now_s)
{
    dhcpmessage_handle(&s_server, request->bytes, request->len, now_s, s_buf, sizeof(s_buf), &s_reply);
}

static void start_server(void)
{
    const dhcpmessage_config_t config = {
        .address = { 192, 168, 4, 1 },
        .netmask = { 255, 255, 255, 0 },
        .pool_first = { 192, 168, 4, 2 },
        .pool_count = 4,
    };
    dhcpmessage_init(&s_server, &config);
}

/* Find option code in the reply; its value, or NULL. */
static const uint8_t *reply_option(uint8_t code, uint8_t *len)
{
    size_t i = 240;

    while (i < s_reply.len) {
        const uint8_t option = s_buf[i++];
        if (option == 0) {
            continue;
        }
        if (option == 255 || i >= s_reply.len) {
            return NULL;
        }
        const uint8_t option_len = s_buf[i++];
        if (option == code) {
            *len = option_len;
            return &s_buf[i];
        }
        i += option_len;
    }
    return NULL;
}

static bool reply_has_address_option(uint8_t code, const uint8_t address[4])
{
    uint8_t len = 0;
    const uint8_t *value = reply_option(code, &len);
    return value != NULL && len == 4 && memcmp(value, address, 4) == 0;
}

static bool reply_has_option(uint8_t code)
{
    uint8_t len = 0;
    return reply_option(code, &len) != NULL;
}

static uint8_t reply_type(void)
{
    uint8_t len = 0;
    const uint8_t *value = reply_option(53, &len);
    return value != NULL && len == 1 ? value[0] : 0;
}

static bool reply_yiaddr(const uint8_t address[4])
{
    return memcmp(&s_buf[16], address, 4) == 0 && memcmp(s_reply.address, address, 4) == 0;
}

static bool reply_to(const uint8_t address[4])
{
    return memcmp(s_reply.to, address, 4) == 0;
}

static void discover(const uint8_t mac[6], uint32_t now_s)
{
    request_t request;
    request_start(&request, DHCPMESSAGE_DISCOVER, mac);
    request_end(&request);
    handle(&request, now_s);
}

static void select_offer(const uint8_t mac[6], const uint8_t address[4], uint32_t now_s)
{
    request_t request;
    request_start(&request, DHCPMESSAGE_REQUEST, mac);
    request_option(&request, 50, address, 4);
    request_option(&request, 54, s_server.config.address, 4);
    request_end(&request);
    handle(&request, now_s);
}

/* DISCOVER, then REQUEST of the offer: the address bound. */
static void join(const uint8_t mac[6], uint32_t now_s, uint8_t address[4])
{
    discover(mac, now_s);
    CHECK(s_reply.type == DHCPMESSAGE_OFFER);
    memcpy(address, s_reply.address, 4);
    select_offer(mac, address, now_s);
    CHECK(s_reply.type == DHCPMESSAGE_ACK);
}

static void test_type_values(void)
{
    CHECK(DHCPMESSAGE_DISCOVER == 1);
    CHECK(DHCPMESSAGE_OFFER == 2);
    CHECK(DHCPMESSAGE_REQUEST == 3);
    CHECK(DHCPMESSAGE_DECLINE == 4);
    CHECK(DHCPMESSAGE_ACK == 5);
    CHECK(DHCPMESSAGE_NAK == 6);
    CHECK(DHCPMESSAGE_RELEASE == 7);
    CHECK(DHCPMESSAGE_INFORM == 8);
}

static void test_offer(void)
{
    uint8_t len = 0;

    start_server();
    discover(s_mac_a, T0);
    CHECK(s_reply.len == DHCPMESSAGE_REPLY_LEN);
    CHECK(s_reply.type == DHCPMESSAGE_OFFER);
    CHECK(reply_type() == DHCPMESSAGE_OFFER);
    CHECK(s_buf[0] == 2 && s_buf[1] == 1 && s_buf[2] == 6);
    CHECK(s_buf[4] == 0x12 && s_buf[5] == 0x34 && s_buf[6] == 0x56 && s_buf[7] == 0x78);
    CHECK(s_buf[10] == 0x80 && s_buf[11] == 0);
    CHECK(memcmp(&s_buf[28], s_mac_a, 6) == 0);
    CHECK(s_buf[236] == 99 && s_buf[237] == 130 && s_buf[238] == 83 && s_buf[239] == 99);
    CHECK(reply_yiaddr(IP(192, 168, 4, 2)));
    CHECK(memcmp(&s_buf[12], IP(0, 0, 0, 0), 4) == 0);
    CHECK(reply_to(IP(255, 255, 255, 255)));
    CHECK(memcmp(s_reply.mac, s_mac_a, 6) == 0);
    CHECK(reply_has_address_option(54, IP(192, 168, 4, 1)));
    CHECK(reply_has_address_option(1, IP(255, 255, 255, 0)));
    const uint8_t *lease_time = reply_option(51, &len);
    CHECK(lease_time != NULL && len == 4);
    if (lease_time != NULL) {
        CHECK(lease_time[0] == 0 && lease_time[1] == 0 && lease_time[2] == 0x0e && lease_time[3] == 0x10);
    }
    CHECK(!s_reply.new_lease);
}

/* The contract: no router and no DNS server unless set. */
static void test_router_and_dns_only_when_set(void)
{
    start_server();
    discover(s_mac_a, T0);
    CHECK(!reply_has_option(3));
    CHECK(!reply_has_option(6));

    const dhcpmessage_config_t config = {
        .address = { 10, 0, 0, 1 },
        .netmask = { 255, 0, 0, 0 },
        .router = { 10, 0, 0, 254 },
        .dns = { 10, 0, 0, 53 },
        .pool_first = { 10, 0, 0, 100 },
        .pool_count = 8,
    };
    dhcpmessage_init(&s_server, &config);
    discover(s_mac_a, T0);
    CHECK(reply_yiaddr(IP(10, 0, 0, 100)));
    CHECK(reply_has_address_option(3, IP(10, 0, 0, 254)));
    CHECK(reply_has_address_option(6, IP(10, 0, 0, 53)));
    CHECK(reply_has_address_option(1, IP(255, 0, 0, 0)));
}

static void test_join(void)
{
    uint8_t address[4];

    start_server();
    join(s_mac_a, T0, address);
    CHECK(memcmp(address, IP(192, 168, 4, 2), 4) == 0);
    CHECK(reply_type() == DHCPMESSAGE_ACK);
    CHECK(reply_yiaddr(IP(192, 168, 4, 2)));
    CHECK(reply_to(IP(255, 255, 255, 255)));
    CHECK(reply_has_option(51));
    CHECK(s_reply.new_lease);

    /* A second client gets the next address */
    join(s_mac_b, T0, address);
    CHECK(memcmp(address, IP(192, 168, 4, 3), 4) == 0);

    /* The first one asks again: the same address */
    discover(s_mac_a, T0 + 10);
    CHECK(reply_yiaddr(IP(192, 168, 4, 2)));
    select_offer(s_mac_a, IP(192, 168, 4, 2), T0 + 10);
    CHECK(s_reply.type == DHCPMESSAGE_ACK);
    CHECK(!s_reply.new_lease);
}

static void test_discover_with_requested_address(void)
{
    request_t request;

    start_server();
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request_option(&request, 50, IP(192, 168, 4, 4), 4);
    request_end(&request);
    handle(&request, T0);
    CHECK(reply_yiaddr(IP(192, 168, 4, 4)));

    /* Outside the pool: any free address */
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_b);
    request_option(&request, 50, IP(192, 168, 4, 77), 4);
    request_end(&request);
    handle(&request, T0);
    CHECK(reply_yiaddr(IP(192, 168, 4, 2)));

    /* Offered to another client: any free address */
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_c);
    request_option(&request, 50, IP(192, 168, 4, 4), 4);
    request_end(&request);
    handle(&request, T0);
    CHECK(reply_yiaddr(IP(192, 168, 4, 3)));
}

static void test_pool_skips_own_address(void)
{
    const dhcpmessage_config_t config = {
        .address = { 192, 168, 4, 3 },
        .netmask = { 255, 255, 255, 0 },
        .pool_first = { 192, 168, 4, 2 },
        .pool_count = 1,
    };
    uint8_t address[4];

    /* The network module never makes such a pool, but the server does not
     * hand out its own address anyway. */
    dhcpmessage_init(&s_server, &config);
    s_server.config.pool_count = 3;
    join(s_mac_a, T0, address);
    join(s_mac_b, T0, address);
    CHECK(memcmp(address, IP(192, 168, 4, 4), 4) == 0);
    discover(s_mac_c, T0);
    CHECK(s_reply.len == 0);
}

static void test_pool_full(void)
{
    uint8_t address[4];
    const uint8_t mac_d[6] = { 0x02, 0, 0, 0, 0, 0x0d };
    const uint8_t mac_e[6] = { 0x02, 0, 0, 0, 0, 0x0e };

    start_server();
    join(s_mac_a, T0, address);
    join(s_mac_b, T0, address);
    join(s_mac_c, T0, address);
    join(mac_d, T0, address);
    CHECK(memcmp(address, IP(192, 168, 4, 5), 4) == 0);
    /* No address left: no offer */
    discover(mac_e, T0 + 100);
    CHECK(s_reply.len == 0);
    /* Once a lease expires, its address goes to the new client */
    discover(mac_e, T0 + DHCPMESSAGE_LEASE_TIME_S);
    CHECK(s_reply.type == DHCPMESSAGE_OFFER);
    CHECK(reply_yiaddr(IP(192, 168, 4, 2)));
}

static void test_unanswered_offer_frees_its_address(void)
{
    start_server();
    s_server.config.pool_count = 1;
    discover(s_mac_a, T0);
    CHECK(reply_yiaddr(IP(192, 168, 4, 2)));
    discover(s_mac_b, T0 + DHCPMESSAGE_OFFER_TIME_S - 1);
    CHECK(s_reply.len == 0);
    discover(s_mac_b, T0 + DHCPMESSAGE_OFFER_TIME_S);
    CHECK(reply_yiaddr(IP(192, 168, 4, 2)));
    /* The first client is late: its address is gone */
    select_offer(s_mac_a, IP(192, 168, 4, 2), T0 + DHCPMESSAGE_OFFER_TIME_S + 1);
    CHECK(s_reply.type == DHCPMESSAGE_NAK);
}

static void test_table_full_of_active_leases(void)
{
    uint8_t address[4];
    uint8_t mac[6] = { 0x02, 0, 0, 0, 1, 0 };

    start_server();
    s_server.config.pool_count = 20;
    for (uint8_t i = 0; i < DHCPMESSAGE_LEASE_COUNT; i++) {
        mac[5] = i;
        join(mac, T0, address);
    }
    mac[5] = 0xff;
    discover(mac, T0);
    CHECK(s_reply.len == 0);
    /* An expired one makes room */
    discover(mac, T0 + DHCPMESSAGE_LEASE_TIME_S);
    CHECK(s_reply.type == DHCPMESSAGE_OFFER);
}

static void test_request_for_another_server(void)
{
    request_t request;

    start_server();
    s_server.config.pool_count = 1;
    discover(s_mac_a, T0);
    request_start(&request, DHCPMESSAGE_REQUEST, s_mac_a);
    request_option(&request, 50, IP(192, 168, 4, 2), 4);
    request_option(&request, 54, IP(192, 168, 4, 254), 4);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.len == 0);
    /* The offer is withdrawn */
    discover(s_mac_b, T0 + 1);
    CHECK(reply_yiaddr(IP(192, 168, 4, 2)));
}

/* A client that comes back after a deck restart asks for its old address
 * without a DISCOVER. */
static void test_init_reboot(void)
{
    request_t request;

    start_server();
    request_start(&request, DHCPMESSAGE_REQUEST, s_mac_a);
    request_option(&request, 50, IP(192, 168, 4, 5), 4);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.type == DHCPMESSAGE_ACK);
    CHECK(reply_yiaddr(IP(192, 168, 4, 5)));
    CHECK(s_reply.new_lease);

    /* Another client's address: NAK, broadcast */
    request_start(&request, DHCPMESSAGE_REQUEST, s_mac_b);
    request_option(&request, 50, IP(192, 168, 4, 5), 4);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.type == DHCPMESSAGE_NAK);
    CHECK(reply_type() == DHCPMESSAGE_NAK);
    CHECK(reply_to(IP(255, 255, 255, 255)));
    CHECK(memcmp(&s_buf[16], IP(0, 0, 0, 0), 4) == 0);
    CHECK(reply_has_address_option(54, IP(192, 168, 4, 1)));
    CHECK(!reply_has_option(51));
    CHECK(!reply_has_option(1));

    /* An address of another network: NAK */
    request_start(&request, DHCPMESSAGE_REQUEST, s_mac_b);
    request_option(&request, 50, IP(10, 0, 0, 7), 4);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.type == DHCPMESSAGE_NAK);

    /* The server's own address: NAK */
    request_start(&request, DHCPMESSAGE_REQUEST, s_mac_b);
    request_option(&request, 50, IP(192, 168, 4, 1), 4);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.type == DHCPMESSAGE_NAK);
}

static void test_request_for_another_address(void)
{
    uint8_t address[4];
    request_t request;

    start_server();
    join(s_mac_a, T0, address);
    request_start(&request, DHCPMESSAGE_REQUEST, s_mac_a);
    request_option(&request, 50, IP(192, 168, 4, 4), 4);
    request_end(&request);
    handle(&request, T0 + 5);
    CHECK(s_reply.type == DHCPMESSAGE_ACK);
    CHECK(reply_yiaddr(IP(192, 168, 4, 4)));
    /* The old address is free again */
    join(s_mac_b, T0 + 6, address);
    CHECK(memcmp(address, IP(192, 168, 4, 2), 4) == 0);
}

static void test_renew(void)
{
    uint8_t address[4];
    request_t request;

    start_server();
    join(s_mac_a, T0, address);
    /* Renewing: unicast, ciaddr set, no option 50 or 54 */
    request_start(&request, DHCPMESSAGE_REQUEST, s_mac_a);
    request.bytes[10] = 0;
    request_ciaddr(&request, address);
    request_end(&request);
    handle(&request, T0 + DHCPMESSAGE_LEASE_TIME_S / 2);
    CHECK(s_reply.type == DHCPMESSAGE_ACK);
    CHECK(reply_yiaddr(address));
    CHECK(memcmp(&s_buf[12], address, 4) == 0);
    CHECK(reply_to(address));
    CHECK(!s_reply.new_lease);
    /* The renewal moved the expiry */
    discover(s_mac_b, T0 + DHCPMESSAGE_LEASE_TIME_S);
    CHECK(reply_yiaddr(IP(192, 168, 4, 3)));
}

static void test_release(void)
{
    uint8_t address[4];
    request_t request;

    start_server();
    s_server.config.pool_count = 1;
    join(s_mac_a, T0, address);
    request_start(&request, DHCPMESSAGE_RELEASE, s_mac_a);
    request_ciaddr(&request, address);
    request_end(&request);
    handle(&request, T0 + 1);
    CHECK(s_reply.len == 0);
    /* The address goes to the next client */
    join(s_mac_b, T0 + 2, address);
    CHECK(memcmp(address, IP(192, 168, 4, 2), 4) == 0);
}

static void test_released_address_comes_back(void)
{
    uint8_t address[4];
    request_t request;

    start_server();
    join(s_mac_a, T0, address);
    request_start(&request, DHCPMESSAGE_RELEASE, s_mac_a);
    request_ciaddr(&request, address);
    request_end(&request);
    handle(&request, T0 + 1);
    join(s_mac_a, T0 + 2, address);
    CHECK(memcmp(address, IP(192, 168, 4, 2), 4) == 0);
    CHECK(s_reply.new_lease);
}

static void test_decline(void)
{
    uint8_t address[4];
    request_t request;

    start_server();
    join(s_mac_a, T0, address);
    request_start(&request, DHCPMESSAGE_DECLINE, s_mac_a);
    request_option(&request, 50, address, 4);
    request_option(&request, 54, IP(192, 168, 4, 1), 4);
    request_end(&request);
    handle(&request, T0 + 1);
    CHECK(s_reply.len == 0);
    /* The address is held for nobody: the client gets another one */
    join(s_mac_a, T0 + 2, address);
    CHECK(memcmp(address, IP(192, 168, 4, 3), 4) == 0);
}

static void test_inform(void)
{
    request_t request;

    start_server();
    request_start(&request, DHCPMESSAGE_INFORM, s_mac_a);
    request_ciaddr(&request, IP(192, 168, 4, 50));
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.type == DHCPMESSAGE_ACK);
    CHECK(memcmp(&s_buf[16], IP(0, 0, 0, 0), 4) == 0);
    CHECK(memcmp(&s_buf[12], IP(192, 168, 4, 50), 4) == 0);
    CHECK(reply_to(IP(192, 168, 4, 50)));
    CHECK(!reply_has_option(51));
    CHECK(reply_has_address_option(1, IP(255, 255, 255, 0)));
    CHECK(!s_reply.new_lease);

    /* Without an address: no reply */
    request_start(&request, DHCPMESSAGE_INFORM, s_mac_a);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.len == 0);
}

static void test_ignored_messages(void)
{
    request_t request;
    const uint8_t group_mac[6] = { 0x01, 0, 0x5e, 0, 0, 1 };
    const uint8_t zero_mac[6] = { 0 };

    start_server();

    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request_end(&request);
    request.bytes[0] = 2; /* a reply */
    handle(&request, T0);
    CHECK(s_reply.len == 0);

    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request_end(&request);
    request.bytes[236] = 0; /* no cookie: BOOTP */
    handle(&request, T0);
    CHECK(s_reply.len == 0);

    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request_end(&request);
    request.bytes[2] = 8; /* not a MAC address */
    handle(&request, T0);
    CHECK(s_reply.len == 0);

    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request_end(&request);
    request.bytes[24] = 10; /* through a relay */
    handle(&request, T0);
    CHECK(s_reply.len == 0);

    request_start(&request, DHCPMESSAGE_DISCOVER, group_mac);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.len == 0);

    request_start(&request, DHCPMESSAGE_DISCOVER, zero_mac);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.len == 0);

    /* Too short */
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    handle(&request, T0);
    dhcpmessage_handle(&s_server, request.bytes, 239, T0, s_buf, sizeof(s_buf), &s_reply);
    CHECK(s_reply.len == 0);

    /* No message type */
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request.bytes[240] = 255;
    handle(&request, T0);
    CHECK(s_reply.len == 0);

    /* Replies from a client, unknown types */
    request_start(&request, DHCPMESSAGE_OFFER, s_mac_a);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.len == 0);
    request_start(&request, 42, s_mac_a);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.len == 0);

    /* No buffer for the reply */
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request_end(&request);
    dhcpmessage_handle(&s_server, request.bytes, request.len, T0, s_buf, DHCPMESSAGE_REPLY_LEN - 1, &s_reply);
    CHECK(s_reply.len == 0);
    dhcpmessage_handle(&s_server, NULL, 300, T0, s_buf, sizeof(s_buf), &s_reply);
    CHECK(s_reply.len == 0);
}

static void test_options_are_read_with_care(void)
{
    request_t request;

    start_server();
    /* Pads, then the type after another option */
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request.len = 240;
    request.bytes[request.len++] = 0;
    request.bytes[request.len++] = 0;
    request_option(&request, 12, (const uint8_t *)"phone", 5);
    request_option(&request, 53, (const uint8_t[]){ DHCPMESSAGE_DISCOVER }, 1);
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.type == DHCPMESSAGE_OFFER);

    /* An option longer than the message ends the options */
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request.bytes[request.len++] = 50;
    request.bytes[request.len++] = 200;
    handle(&request, T0);
    CHECK(s_reply.type == DHCPMESSAGE_OFFER);

    /* A type option of the wrong length is no type */
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request.bytes[241] = 2;
    request.bytes[243] = 0;
    request.len = 244;
    request_end(&request);
    handle(&request, T0);
    CHECK(s_reply.len == 0);

    /* A code as the last byte */
    request_start(&request, DHCPMESSAGE_DISCOVER, s_mac_a);
    request.bytes[request.len++] = 50;
    handle(&request, T0);
    CHECK(s_reply.type == DHCPMESSAGE_OFFER);
}

int main(void)
{
    test_type_values();
    test_offer();
    test_router_and_dns_only_when_set();
    test_join();
    test_discover_with_requested_address();
    test_pool_skips_own_address();
    test_pool_full();
    test_unanswered_offer_frees_its_address();
    test_table_full_of_active_leases();
    test_request_for_another_server();
    test_init_reboot();
    test_request_for_another_address();
    test_renew();
    test_release();
    test_released_address_comes_back();
    test_decline();
    test_inform();
    test_ignored_messages();
    test_options_are_read_with_care();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("dhcp message tests passed\n");
    return EXIT_SUCCESS;
}

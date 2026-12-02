#include "network_config.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int s_failures;

#define CHECK(cond_)                                                       \
    do {                                                                   \
        if (!(cond_)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond_);        \
            s_failures++;                                                  \
        }                                                                  \
    } while (0)

static const uint8_t s_mac[NETWORK_CONFIG_MAC_LEN] = { 0x02, 0x00, 0x00, 0x1a, 0x2b, 0x3c };

static void set4(uint8_t out[4], uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    out[0] = a;
    out[1] = b;
    out[2] = c;
    out[3] = d;
}

static bool eq4(const uint8_t v[4], uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    return v[0] == a && v[1] == b && v[2] == c && v[3] == d;
}

/* 192.168.4.1/24, the usual AP setup */
static void static_config(network_config_t *config, uint8_t mode)
{
    network_config_reset(config, s_mac);
    config->ipv4_mode = mode;
    set4(config->static_address, 192, 168, 4, 1);
    config->static_prefix_len = 24;
}

static int32_t check(const network_config_t *config, network_link_t link)
{
    const char *why = NULL;
    int32_t err = network_config_check(config, link, NULL, &why);
    if (err != 0) {
        CHECK(why != NULL && why[0] != '\0');
    }
    return err;
}

static void test_mode_and_state_values_are_the_contract_values(void)
{
    CHECK(NETWORK_IPV4_MODE_DISABLED == 0);
    CHECK(NETWORK_IPV4_MODE_AUTO == 1);
    CHECK(NETWORK_IPV4_MODE_STATIC == 2);
    CHECK(NETWORK_IPV4_MODE_SERVER == 3);
    CHECK(NETWORK_IPV4_STATE_DOWN == 0);
    CHECK(NETWORK_IPV4_STATE_CONFIGURING == 1);
    CHECK(NETWORK_IPV4_STATE_UP == 2);
}

static void test_defaults(void)
{
    network_config_t config;

    memset(&config, 0xa5, sizeof(config));
    network_config_reset(&config, s_mac);
    CHECK(strcmp(config.hostname, "bccam-1a2b3c") == 0);
    CHECK(config.ipv4_mode == NETWORK_IPV4_MODE_AUTO);
    CHECK(eq4(config.static_address, 0, 0, 0, 0));
    CHECK(config.static_prefix_len == 0);
    CHECK(eq4(config.static_gateway, 0, 0, 0, 0));
    CHECK(eq4(config.static_dns, 0, 0, 0, 0));
    CHECK(eq4(config.dhcp_first, 0, 0, 0, 0));
    CHECK(config.dhcp_count == 0);
}

static void test_hostname_rules(void)
{
    char long_name[NETWORK_CONFIG_HOSTNAME_MAX_LEN + 2];

    CHECK(network_config_hostname_valid("cam", 3));
    CHECK(network_config_hostname_valid("Lab-Cam-2", 9));
    CHECK(network_config_hostname_valid("a", 1));
    CHECK(!network_config_hostname_valid("", 0));
    CHECK(!network_config_hostname_valid("-cam", 4));
    CHECK(!network_config_hostname_valid("cam-", 4));
    CHECK(!network_config_hostname_valid("cam.local", 9));
    CHECK(!network_config_hostname_valid("cam_1", 5));
    CHECK(!network_config_hostname_valid("cam 1", 5));
    CHECK(!network_config_hostname_valid("c\0m", 3));
    CHECK(!network_config_hostname_valid("caf\xc3\xa9", 5));
    memset(long_name, 'a', sizeof(long_name));
    CHECK(network_config_hostname_valid(long_name, NETWORK_CONFIG_HOSTNAME_MAX_LEN));
    CHECK(!network_config_hostname_valid(long_name, NETWORK_CONFIG_HOSTNAME_MAX_LEN + 1));
}

static void test_set_hostname(void)
{
    network_config_t config;

    network_config_reset(&config, s_mac);
    CHECK(network_config_set_hostname(&config, "lab-cam", 7, s_mac) == 0);
    CHECK(strcmp(config.hostname, "lab-cam") == 0);
    CHECK(network_config_set_hostname(&config, "bad name", 8, s_mac) == -EINVAL);
    CHECK(strcmp(config.hostname, "lab-cam") == 0);
    /* Empty restores the default */
    CHECK(network_config_set_hostname(&config, "", 0, s_mac) == 0);
    CHECK(strcmp(config.hostname, "bccam-1a2b3c") == 0);
}

static void test_modes_per_link(void)
{
    network_config_t config;

    static_config(&config, NETWORK_IPV4_MODE_AUTO);
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);
    CHECK(check(&config, NETWORK_LINK_AP) == -EINVAL);

    static_config(&config, NETWORK_IPV4_MODE_STATIC);
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);
    CHECK(check(&config, NETWORK_LINK_AP) == 0);

    static_config(&config, NETWORK_IPV4_MODE_SERVER);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    CHECK(check(&config, NETWORK_LINK_AP) == 0);

    /* No IPv6, so IPv4 cannot be disabled */
    static_config(&config, NETWORK_IPV4_MODE_DISABLED);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    CHECK(check(&config, NETWORK_LINK_AP) == -EINVAL);

    static_config(&config, NETWORK_IPV4_MODE_COUNT);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
}

static void test_auto_ignores_static_settings(void)
{
    network_config_t config;

    network_config_reset(&config, s_mac);
    set4(config.static_address, 255, 255, 255, 255);
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);
}

static void test_static_address_rules(void)
{
    network_config_t config;

    static_config(&config, NETWORK_IPV4_MODE_STATIC);
    config.static_prefix_len = 0;
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    config.static_prefix_len = 31;
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    config.static_prefix_len = 1;
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);
    config.static_prefix_len = 30;
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);

    static_config(&config, NETWORK_IPV4_MODE_STATIC);
    set4(config.static_address, 0, 0, 0, 0);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_address, 192, 168, 4, 0);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_address, 192, 168, 4, 255);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_address, 192, 168, 4, 254);
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);
}

static void test_unicast_rules(void)
{
    network_config_t config;

    /* The address: not this network, loopback, multicast or reserved */
    static_config(&config, NETWORK_IPV4_MODE_STATIC);
    config.static_prefix_len = 8;
    set4(config.static_address, 0, 1, 2, 3);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_address, 127, 0, 0, 1);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_address, 224, 0, 0, 251);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_address, 239, 1, 2, 3);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_address, 240, 1, 2, 3);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_address, 1, 2, 3, 4);
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);
    set4(config.static_address, 223, 1, 2, 3);
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);

    /* The gateway, in a subnet that holds unicast and multicast addresses */
    static_config(&config, NETWORK_IPV4_MODE_STATIC);
    set4(config.static_address, 192, 168, 4, 1);
    config.static_prefix_len = 1;
    set4(config.static_gateway, 224, 0, 0, 1);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_gateway, 200, 0, 0, 1);
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);

    /* The DNS server: anywhere, but unicast */
    static_config(&config, NETWORK_IPV4_MODE_STATIC);
    set4(config.static_dns, 9, 9, 9, 9);
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);
    set4(config.static_dns, 127, 0, 0, 53);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_dns, 224, 0, 0, 251);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_dns, 255, 255, 255, 255);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
}

static void test_gateway_rules(void)
{
    network_config_t config;

    static_config(&config, NETWORK_IPV4_MODE_STATIC);
    set4(config.static_gateway, 192, 168, 4, 254);
    CHECK(check(&config, NETWORK_LINK_STATION) == 0);
    set4(config.static_gateway, 192, 168, 5, 1);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_gateway, 192, 168, 4, 1);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_gateway, 192, 168, 4, 0);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
    set4(config.static_gateway, 192, 168, 4, 255);
    CHECK(check(&config, NETWORK_LINK_STATION) == -EINVAL);
}

static int32_t pool_of(const network_config_t *config, network_config_pool_t *pool)
{
    return network_config_check(config, NETWORK_LINK_AP, pool, NULL);
}

static void test_default_pool(void)
{
    network_config_t config;
    network_config_pool_t pool;

    static_config(&config, NETWORK_IPV4_MODE_SERVER);
    CHECK(pool_of(&config, &pool) == 0);
    CHECK(eq4(pool.first, 192, 168, 4, 2));
    CHECK(pool.count == NETWORK_CONFIG_DHCP_DEFAULT_COUNT);

    /* Device at the top of the subnet: the pool starts at the bottom and
     * stops before the device */
    config.static_prefix_len = 28;
    set4(config.static_address, 192, 168, 4, 14);
    CHECK(pool_of(&config, &pool) == 0);
    CHECK(eq4(pool.first, 192, 168, 4, 1));
    CHECK(pool.count == 8);

    /* Smallest subnet: one address left */
    config.static_prefix_len = 30;
    set4(config.static_address, 192, 168, 4, 1);
    CHECK(pool_of(&config, &pool) == 0);
    CHECK(eq4(pool.first, 192, 168, 4, 2));
    CHECK(pool.count == 1);
    set4(config.static_address, 192, 168, 4, 2);
    CHECK(pool_of(&config, &pool) == 0);
    CHECK(eq4(pool.first, 192, 168, 4, 1));
    CHECK(pool.count == 1);

    /* Pool start given, count chosen: stops before the device */
    static_config(&config, NETWORK_IPV4_MODE_SERVER);
    set4(config.static_address, 192, 168, 4, 100);
    set4(config.dhcp_first, 192, 168, 4, 97);
    CHECK(pool_of(&config, &pool) == 0);
    CHECK(eq4(pool.first, 192, 168, 4, 97));
    CHECK(pool.count == 3);
}

static void test_given_pool(void)
{
    network_config_t config;
    network_config_pool_t pool;

    static_config(&config, NETWORK_IPV4_MODE_SERVER);
    set4(config.dhcp_first, 192, 168, 4, 100);
    config.dhcp_count = 50;
    CHECK(pool_of(&config, &pool) == 0);
    CHECK(eq4(pool.first, 192, 168, 4, 100));
    CHECK(pool.count == 50);

    /* Up to the last address before broadcast */
    config.dhcp_count = 155;
    CHECK(pool_of(&config, &pool) == 0);
    config.dhcp_count = 156;
    CHECK(pool_of(&config, &pool) == -EINVAL);

    /* Anywhere in a larger subnet, not only the device's last byte */
    static_config(&config, NETWORK_IPV4_MODE_SERVER);
    set4(config.static_address, 10, 0, 0, 1);
    config.static_prefix_len = 16;
    set4(config.dhcp_first, 10, 0, 5, 250);
    config.dhcp_count = 20;
    CHECK(pool_of(&config, &pool) == 0);
    CHECK(eq4(pool.first, 10, 0, 5, 250));

    static_config(&config, NETWORK_IPV4_MODE_SERVER);
    set4(config.dhcp_first, 192, 168, 5, 10);
    CHECK(pool_of(&config, &pool) == -EINVAL);
    set4(config.dhcp_first, 192, 168, 4, 0);
    config.dhcp_count = 4;
    /* 0.0.0.0 means default, but 192.168.4.0 is the network address */
    CHECK(pool_of(&config, &pool) == -EINVAL);
    set4(config.dhcp_first, 192, 168, 4, 255);
    CHECK(pool_of(&config, &pool) == -EINVAL);
    /* Holds the device's own address */
    set4(config.dhcp_first, 192, 168, 4, 1);
    CHECK(pool_of(&config, &pool) == -EINVAL);
    static_config(&config, NETWORK_IPV4_MODE_SERVER);
    set4(config.static_address, 192, 168, 4, 50);
    set4(config.dhcp_first, 192, 168, 4, 40);
    config.dhcp_count = 11;
    CHECK(pool_of(&config, &pool) == -EINVAL);
    config.dhcp_count = 10;
    CHECK(pool_of(&config, &pool) == 0);

    /* Holds the gateway or the DNS server */
    static_config(&config, NETWORK_IPV4_MODE_SERVER);
    set4(config.static_gateway, 192, 168, 4, 5);
    CHECK(pool_of(&config, &pool) == -EINVAL);
    set4(config.static_gateway, 192, 168, 4, 254);
    CHECK(pool_of(&config, &pool) == 0);
    set4(config.static_dns, 192, 168, 4, 10);
    CHECK(pool_of(&config, &pool) == 0);
    set4(config.static_dns, 192, 168, 4, 9);
    CHECK(pool_of(&config, &pool) == -EINVAL);
    set4(config.static_dns, 8, 8, 8, 8);
    CHECK(pool_of(&config, &pool) == 0);
}

static void test_no_pool_outside_server_mode(void)
{
    network_config_t config;
    network_config_pool_t pool;

    static_config(&config, NETWORK_IPV4_MODE_STATIC);
    memset(&pool, 0xa5, sizeof(pool));
    CHECK(pool_of(&config, &pool) == 0);
    CHECK(eq4(pool.first, 0, 0, 0, 0));
    CHECK(pool.count == 0);
}

static void test_prefix_conversions(void)
{
    uint8_t mask[4];

    network_config_prefix_to_netmask(24, mask);
    CHECK(eq4(mask, 255, 255, 255, 0));
    network_config_prefix_to_netmask(0, mask);
    CHECK(eq4(mask, 0, 0, 0, 0));
    network_config_prefix_to_netmask(30, mask);
    CHECK(eq4(mask, 255, 255, 255, 252));
    network_config_prefix_to_netmask(32, mask);
    CHECK(eq4(mask, 255, 255, 255, 255));
    network_config_prefix_to_netmask(1, mask);
    CHECK(eq4(mask, 128, 0, 0, 0));

    set4(mask, 255, 255, 240, 0);
    CHECK(network_config_netmask_to_prefix(mask) == 20);
    set4(mask, 0, 0, 0, 0);
    CHECK(network_config_netmask_to_prefix(mask) == 0);
    set4(mask, 255, 255, 255, 255);
    CHECK(network_config_netmask_to_prefix(mask) == 32);
}

int main(void)
{
    test_mode_and_state_values_are_the_contract_values();
    test_defaults();
    test_hostname_rules();
    test_set_hostname();
    test_modes_per_link();
    test_auto_ignores_static_settings();
    test_static_address_rules();
    test_unicast_rules();
    test_gateway_rules();
    test_default_pool();
    test_given_pool();
    test_no_pool_outside_server_mode();
    test_prefix_conversions();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("network config tests passed\n");
    return 0;
}

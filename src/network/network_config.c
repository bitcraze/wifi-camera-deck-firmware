#include "network_config.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define NETWORK_CONFIG_LAST_MAC_BYTES 3u

static uint32_t to_host(const uint8_t address[NETWORK_CONFIG_IPV4_LEN])
{
    return ((uint32_t)address[0] << 24) | ((uint32_t)address[1] << 16) | ((uint32_t)address[2] << 8) |
           (uint32_t)address[3];
}

static void to_bytes(uint32_t address, uint8_t bytes[NETWORK_CONFIG_IPV4_LEN])
{
    bytes[0] = (uint8_t)(address >> 24);
    bytes[1] = (uint8_t)(address >> 16);
    bytes[2] = (uint8_t)(address >> 8);
    bytes[3] = (uint8_t)address;
}

static uint32_t mask_of(uint8_t prefix_len)
{
    return prefix_len == 0u ? 0u : 0xffffffffu << (32u - prefix_len);
}

void network_config_prefix_to_netmask(uint8_t prefix_len, uint8_t netmask[NETWORK_CONFIG_IPV4_LEN])
{
    if (prefix_len > 32u) {
        prefix_len = 32u;
    }
    to_bytes(mask_of(prefix_len), netmask);
}

uint8_t network_config_netmask_to_prefix(const uint8_t netmask[NETWORK_CONFIG_IPV4_LEN])
{
    uint32_t mask = to_host(netmask);
    uint8_t prefix_len = 0u;

    while (prefix_len < 32u && (mask & 0x80000000u) != 0u) {
        prefix_len++;
        mask <<= 1;
    }
    return prefix_len;
}

void network_config_default_hostname(const uint8_t mac[NETWORK_CONFIG_MAC_LEN], char *hostname,
                                     size_t size)
{
    const uint8_t *id = &mac[NETWORK_CONFIG_MAC_LEN - NETWORK_CONFIG_LAST_MAC_BYTES];

    snprintf(hostname, size, NETWORK_CONFIG_HOSTNAME_PREFIX "%02x%02x%02x", id[0], id[1], id[2]);
}

void network_config_reset(network_config_t *config, const uint8_t mac[NETWORK_CONFIG_MAC_LEN])
{
    memset(config, 0, sizeof(*config));
    network_config_default_hostname(mac, config->hostname, sizeof(config->hostname));
    config->ipv4_mode = NETWORK_IPV4_MODE_AUTO;
}

static bool is_label_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
}

bool network_config_hostname_valid(const char *hostname, size_t len)
{
    if (hostname == NULL || len == 0u || len > NETWORK_CONFIG_HOSTNAME_MAX_LEN ||
        hostname[0] == '-' || hostname[len - 1u] == '-') {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (!is_label_char(hostname[i])) {
            return false;
        }
    }
    return true;
}

int32_t network_config_set_hostname(network_config_t *config, const char *hostname, size_t len,
                                    const uint8_t mac[NETWORK_CONFIG_MAC_LEN])
{
    if (len == 0u) {
        network_config_default_hostname(mac, config->hostname, sizeof(config->hostname));
        return 0;
    }
    if (!network_config_hostname_valid(hostname, len)) {
        return -EINVAL;
    }
    memcpy(config->hostname, hostname, len);
    config->hostname[len] = '\0';
    return 0;
}

/* Whether a host order address can be a host's: not in 0.0.0.0/8 (this
 * network), 127.0.0.0/8 (loopback), 224.0.0.0/4 (multicast) or 240.0.0.0/4
 * (reserved, with the limited broadcast address). */
static bool is_unicast(uint32_t address)
{
    const uint32_t first_byte = address >> 24;
    return first_byte != 0u && first_byte != 127u && first_byte < 224u;
}

static int32_t fail(const char **why, const char *text)
{
    if (why != NULL) {
        *why = text;
    }
    return -EINVAL;
}

/* Resolve and check the pool of server mode. network, broadcast and own are
 * host order. */
static int32_t resolve_pool(const network_config_t *config, uint32_t network, uint32_t broadcast,
                            uint32_t own, network_config_pool_t *pool, const char **why)
{
    const uint32_t gateway = to_host(config->static_gateway);
    const uint32_t dns = to_host(config->static_dns);
    uint32_t first = to_host(config->dhcp_first);
    uint32_t count = config->dhcp_count;

    if (first == 0u) {
        first = own + 1u;
        if (first >= broadcast) {
            first = network + 1u;
        }
    }
    if (first <= network || first >= broadcast) {
        return fail(why, "DHCP pool outside the subnet");
    }
    if (count == 0u) {
        /* As many addresses as fit before the device's own address or the
         * broadcast address, up to the default. */
        uint32_t end = own > first ? own : broadcast;
        count = end - first;
        if (count > NETWORK_CONFIG_DHCP_DEFAULT_COUNT) {
            count = NETWORK_CONFIG_DHCP_DEFAULT_COUNT;
        }
        if (count == 0u) {
            return fail(why, "no room for a DHCP pool");
        }
    }
    /* last cannot wrap: first is below broadcast and count is at most 255 */
    uint32_t last = first + count - 1u;
    if (last >= broadcast) {
        return fail(why, "DHCP pool outside the subnet");
    }
    if (own >= first && own <= last) {
        return fail(why, "DHCP pool holds the device address");
    }
    if ((gateway >= first && gateway <= last) || (dns >= first && dns <= last)) {
        return fail(why, "DHCP pool holds the gateway or DNS server");
    }
    if (pool != NULL) {
        to_bytes(first, pool->first);
        pool->count = (uint8_t)count;
    }
    return 0;
}

int32_t network_config_check(const network_config_t *config, network_link_t link,
                             network_config_pool_t *pool, const char **why)
{
    if (pool != NULL) {
        memset(pool, 0, sizeof(*pool));
    }
    switch (config->ipv4_mode) {
    case NETWORK_IPV4_MODE_DISABLED:
        return fail(why, "IPv4 cannot be disabled, no IPv6");
    case NETWORK_IPV4_MODE_AUTO:
        if (link == NETWORK_LINK_AP) {
            return fail(why, "auto mode needs a DHCP server, use static or server on an AP");
        }
        return 0;
    case NETWORK_IPV4_MODE_STATIC:
        break;
    case NETWORK_IPV4_MODE_SERVER:
        if (link != NETWORK_LINK_AP) {
            return fail(why, "server mode only on an AP");
        }
        break;
    default:
        return fail(why, "unknown IPv4 mode");
    }

    if (config->static_prefix_len == 0u || config->static_prefix_len > NETWORK_CONFIG_PREFIX_LEN_MAX) {
        return fail(why, "no prefix length set");
    }
    const uint32_t mask = mask_of(config->static_prefix_len);
    const uint32_t own = to_host(config->static_address);
    const uint32_t network = own & mask;
    const uint32_t broadcast = network | ~mask;
    if (own == 0u) {
        return fail(why, "no address set");
    }
    if (!is_unicast(own)) {
        return fail(why, "address is not a unicast address");
    }
    if (own == network || own == broadcast) {
        return fail(why, "address is the network or broadcast address");
    }
    const uint32_t gateway = to_host(config->static_gateway);
    if (gateway != 0u &&
        ((gateway & mask) != network || gateway == network || gateway == broadcast || gateway == own)) {
        return fail(why, "gateway not another address of the subnet");
    }
    if (gateway != 0u && !is_unicast(gateway)) {
        return fail(why, "gateway is not a unicast address");
    }
    const uint32_t dns = to_host(config->static_dns);
    if (dns != 0u && !is_unicast(dns)) {
        return fail(why, "DNS server is not a unicast address");
    }
    if (config->ipv4_mode == NETWORK_IPV4_MODE_SERVER) {
        return resolve_pool(config, network, broadcast, own, pool, why);
    }
    return 0;
}

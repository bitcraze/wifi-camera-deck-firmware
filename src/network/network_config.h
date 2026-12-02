#pragma once

/* Network configuration: the settings of the bitcraze.network contract, the
 * rules for a hostname, and the checks that the link's start command makes
 * before it applies the settings. Free of SDK dependencies. Internal header
 * of the network module.
 *
 * Addresses are 4 bytes in network byte order, the order of the dotted
 * notation, as on the API Service paths. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "network.h" /* network_ipv4_mode_t, network_link_t */

#define NETWORK_CONFIG_HOSTNAME_MAX_LEN 63u
#define NETWORK_CONFIG_HOSTNAME_PREFIX "bccam-"
/* The prefix and the last 3 bytes of the MAC address in lower-case hex */
#define NETWORK_CONFIG_HOSTNAME_DEFAULT_LEN (sizeof(NETWORK_CONFIG_HOSTNAME_PREFIX) - 1u + 6u)
#define NETWORK_CONFIG_MAC_LEN 6u
#define NETWORK_CONFIG_IPV4_LEN 4u
#define NETWORK_CONFIG_PREFIX_LEN_MAX 30u
/* Pool size when ipv4.dhcp_count is 0 */
#define NETWORK_CONFIG_DHCP_DEFAULT_COUNT 8u

typedef struct {
    char hostname[NETWORK_CONFIG_HOSTNAME_MAX_LEN + 1]; /* NUL-terminated, never empty */
    uint8_t ipv4_mode;                                  /* a network_ipv4_mode_t */
    uint8_t static_address[NETWORK_CONFIG_IPV4_LEN];
    uint8_t static_prefix_len; /* 0 for none */
    uint8_t static_gateway[NETWORK_CONFIG_IPV4_LEN];
    uint8_t static_dns[NETWORK_CONFIG_IPV4_LEN];
    uint8_t dhcp_first[NETWORK_CONFIG_IPV4_LEN]; /* 0.0.0.0: the device chooses */
    uint8_t dhcp_count;                          /* 0: the device chooses */
} network_config_t;

/* The DHCP server pool once the defaults are resolved. */
typedef struct {
    uint8_t first[NETWORK_CONFIG_IPV4_LEN];
    uint8_t count;
} network_config_pool_t;

/**
 * @brief Set the configuration to the contract defaults: auto mode, no
 * static address, and the default hostname of mac.
 */
void network_config_reset(network_config_t *config, const uint8_t mac[NETWORK_CONFIG_MAC_LEN]);

/**
 * @brief Write the default hostname of a device with this MAC address, such
 * as "bccam-1a2b3c".
 *
 * @param size At least NETWORK_CONFIG_HOSTNAME_DEFAULT_LEN + 1.
 */
void network_config_default_hostname(const uint8_t mac[NETWORK_CONFIG_MAC_LEN], char *hostname,
                                     size_t size);

/**
 * @brief Whether a hostname is one DNS label: 1 to 63 ASCII letters, digits
 * and hyphens, not starting or ending with a hyphen.
 */
bool network_config_hostname_valid(const char *hostname, size_t len);

/**
 * @brief Store a hostname. An empty one restores the default of mac.
 *
 * @return 0, or -EINVAL if it is not one DNS label.
 */
int32_t network_config_set_hostname(network_config_t *config, const char *hostname, size_t len,
                                    const uint8_t mac[NETWORK_CONFIG_MAC_LEN]);

/**
 * @brief Check the settings together, for a link of this kind, and resolve
 * the DHCP server pool.
 *
 * The rules of the contract: a contiguous prefix from /1 to /30, a unicast
 * address that is not the network or broadcast address of its subnet, a
 * gateway that is 0.0.0.0 or another host address of the subnet, a DNS server
 * that is 0.0.0.0 or unicast, and a pool inside the subnet that does not hold
 * the device's own address, the gateway or the DNS server. Unicast: not in
 * 0.0.0.0/8, 127.0.0.0/8, 224.0.0.0/4 or 240.0.0.0/4. The rules of this device: auto
 * mode only on a station, server mode only on an AP, and IPv4 cannot be
 * disabled since the device has no IPv6.
 *
 * @param pool Out: the pool in server mode, with the defaults resolved.
 *             Zeroed in the other modes. May be NULL.
 * @param why  Out: on failure, why, in a few words for the client. May be
 *             NULL.
 *
 * @return 0, or -EINVAL when the settings cannot be applied.
 */
int32_t network_config_check(const network_config_t *config, network_link_t link,
                             network_config_pool_t *pool, const char **why);

/**
 * @brief The netmask of a prefix length, in network byte order.
 */
void network_config_prefix_to_netmask(uint8_t prefix_len, uint8_t netmask[NETWORK_CONFIG_IPV4_LEN]);

/**
 * @brief The prefix length of a netmask in network byte order, the number of
 * leading one bits.
 */
uint8_t network_config_netmask_to_prefix(const uint8_t netmask[NETWORK_CONFIG_IPV4_LEN]);

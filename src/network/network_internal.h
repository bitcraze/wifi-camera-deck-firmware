#pragma once

/* Shared by the units of the network module: network.c owns the state,
 * network_api.c serves it on the API Service paths. */

#include <stdint.h>

#include "network_config.h"

/* What runs, for the status paths. Addresses in network byte order, all 0
 * unless the state is up. */
typedef struct {
    uint8_t state; /* a network_ipv4_state_t */
    uint8_t address[NETWORK_CONFIG_IPV4_LEN];
    uint8_t prefix_len;
    uint8_t gateway[NETWORK_CONFIG_IPV4_LEN];
    uint8_t dns[NETWORK_CONFIG_IPV4_LEN];
} network_status_t;

/**
 * @brief Take the lock and give access to the stored settings and the MAC
 * address. Release with network_unlock_stored(), soon: do not call lwIP or
 * the API Service in between.
 */
void network_lock_stored(network_config_t **config, const uint8_t **mac);

void network_unlock_stored(void);

/**
 * @brief What runs: the IPv4 state, and the address, prefix length, gateway
 * and DNS server in use.
 */
int32_t network_get_status(network_status_t *status);

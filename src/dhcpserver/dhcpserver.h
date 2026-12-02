#pragma once

/*
 * The DHCP server of the network's server mode: hands out the addresses of
 * a pool to the clients on one netif, such as the stations joined to the
 * deck's AP. The messages and the leases are in dhcpmessage.c; this unit
 * runs them on an lwIP UDP socket, in the lwIP thread.
 */

#include <stdint.h>

#include "dhcpmessage.h"

struct netif;

/**
 * @brief Serve the clients on netif, with no leases. Stops a running server
 * first. Called without the lwIP core lock.
 *
 * @return 0, -ENOMEM if lwIP has no socket left, or -EADDRINUSE if port 67
 *         is taken.
 */
int32_t dhcpserver_start(struct netif *netif, const dhcpmessage_config_t *config);

/**
 * @brief Stop serving. Does nothing if the server is stopped. Called without
 * the lwIP core lock.
 */
void dhcpserver_stop(void);

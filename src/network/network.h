#pragma once

/* The deck on an IP network: the settings of the bitcraze.network contract,
 * applied by the link when it comes up, and the IPv4 state. The link (the
 * wifi module) calls network_prepare() from its start command, then
 * network_set_link_up() and network_set_link_down() as the link comes and
 * goes. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct netif;

/* The values of the path network.ipv4.mode. */
typedef enum {
    NETWORK_IPV4_MODE_DISABLED = 0,
    NETWORK_IPV4_MODE_AUTO = 1,
    NETWORK_IPV4_MODE_STATIC = 2,
    NETWORK_IPV4_MODE_SERVER = 3,
} network_ipv4_mode_t;

#define NETWORK_IPV4_MODE_COUNT 4u

/* The values of the path network.ipv4.state. */
typedef enum {
    NETWORK_IPV4_STATE_DOWN = 0,
    NETWORK_IPV4_STATE_CONFIGURING = 1,
    NETWORK_IPV4_STATE_UP = 2,
} network_ipv4_state_t;

/* The kind of link that carries the network. */
typedef enum {
    NETWORK_LINK_STATION = 0, /* joined to a network that has its own DHCP server */
    NETWORK_LINK_AP = 1,      /* the deck runs the network */
} network_link_t;

/**
 * @brief Create the lock, and set the settings to their defaults, the
 * hostname from the MAC address. Called once at boot, before wifi_init().
 *
 * @return 0, or -1 if the lock could not be created.
 */
int32_t network_init(void);

/**
 * @brief Check the stored settings for a link of this kind, and keep them
 * for the next network_set_link_up(). Called by the link's start command,
 * which answers command_rejected on failure and then changes nothing.
 *
 * @param why Out: on failure, why, in a few words for the client.
 *
 * @return 0, or -EINVAL if the settings cannot be applied on this link.
 */
int32_t network_prepare(network_link_t link, const char **why);

/**
 * @brief Bring IPv4 up on netif with the settings kept by network_prepare():
 * start the DHCP client in auto mode, or set the static address, and in
 * server mode start the DHCP server. Called in the WiFi event task when the
 * link is up.
 */
void network_set_link_up(struct netif *netif);

/**
 * @brief Take IPv4 down: stop the DHCP client or server, clear the address.
 * Called when the link goes down, in the WiFi event task, and by the link's
 * start and stop commands, in the API Service task. Does nothing while it is
 * down.
 */
void network_set_link_down(void);

/**
 * @brief The address of the netif changed, in auto mode by DHCP: update the
 * IPv4 state. Called in the WiFi event task. Ignored if the link went down
 * or up again meanwhile.
 */
void network_handle_address_change(void);

/**
 * @brief A number that changes each time the link goes up or down: a user
 * of the netif that sees it change starts over, also when the link came
 * back on the same netif and address, possibly with another hostname.
 */
uint32_t network_get_link_generation(void);

/**
 * @brief Whether IPv4 is up: the deck has an address.
 */
bool network_get_ready(void);

/**
 * @brief The netif that carries the network, NULL while the link is down.
 */
struct netif *network_get_netif(void);

/**
 * @brief The hostname in use since the link came up, or the stored one while
 * it is down. NUL-terminated.
 *
 * @param size At least 64.
 */
int32_t network_get_hostname(char *hostname, size_t size);

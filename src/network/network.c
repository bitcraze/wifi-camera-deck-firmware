#include "network.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include <lwip/dhcp.h>
#include <lwip/dns.h>
#include <lwip/ip4_addr.h>
#include <lwip/netif.h>
#include <lwip/tcpip.h>
#include "platform_al.h"

#include "apiservice.h"
#include "consoleservice.h"
#include "dhcpserver.h"
#include "network_config.h"
#include "network_internal.h"

/* Guards everything below. Never held while lwIP is called. */
static SemaphoreHandle_t s_lock;
static StaticSemaphore_t s_lock_storage;

static uint8_t s_mac[NETWORK_CONFIG_MAC_LEN];
/* The settings written by the client */
static network_config_t s_stored;
/* The settings kept by network_prepare(), applied by the next link up */
static network_config_t s_prepared;
static network_config_pool_t s_prepared_pool;
/* The settings applied by the last link up, in use while the link is up */
static network_config_t s_running;
static network_config_pool_t s_running_pool;
static struct netif *s_netif;
static uint8_t s_state;
/* Changes on every link up and down, so that work that started on one link
 * is not applied to the next. */
static uint32_t s_link_generation;

static void lock(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(s_lock);
}

static void to_ip4(const uint8_t bytes[NETWORK_CONFIG_IPV4_LEN], ip4_addr_t *address)
{
    IP4_ADDR(address, bytes[0], bytes[1], bytes[2], bytes[3]);
}

static void from_ip4(const ip4_addr_t *address, uint8_t bytes[NETWORK_CONFIG_IPV4_LEN])
{
    /* ip4_addr_t holds the address in network byte order */
    memcpy(bytes, &address->addr, NETWORK_CONFIG_IPV4_LEN);
}

/* Set the state and notify it. Called without the lock. */
static void set_state(uint8_t state)
{
    lock();
    bool changed = s_state != state;
    s_state = state;
    unlock();
    if (changed) {
        apiservice_notify("network.ipv4.state");
    }
}

/* Set the state if the link of generation is still up. Called without the
 * lock. Returns whether the state changed. */
static bool set_state_on_link(uint32_t generation, uint8_t state)
{
    lock();
    bool changed = s_netif != NULL && s_link_generation == generation && s_state != state;
    if (changed) {
        s_state = state;
    }
    unlock();
    if (changed) {
        apiservice_notify("network.ipv4.state");
    }
    return changed;
}

/* Start the DHCP server of the server mode on netif. */
static void start_dhcp_server(struct netif *netif, const network_config_t *config,
                              const network_config_pool_t *pool)
{
    dhcpmessage_config_t server = { 0 };

    memcpy(server.address, config->static_address, sizeof(server.address));
    network_config_prefix_to_netmask(config->static_prefix_len, server.netmask);
    /* 0.0.0.0 for none: the clients then get no router or DNS option */
    memcpy(server.router, config->static_gateway, sizeof(server.router));
    memcpy(server.dns, config->static_dns, sizeof(server.dns));
    memcpy(server.pool_first, pool->first, sizeof(server.pool_first));
    server.pool_count = pool->count;

    const int32_t err = dhcpserver_start(netif, &server);
    if (err != 0) {
        CONSOLE_ERROR(NET, "DHCP server not started (%ld)", (long)err);
        return;
    }
    CONSOLE_INFO(NET, "DHCP server on, %u addresses from %u.%u.%u.%u", (unsigned)pool->count,
                 pool->first[0], pool->first[1], pool->first[2], pool->first[3]);
}

/* Called without the lwIP core lock. */
static void report_up(struct netif *netif)
{
    char address[IP4ADDR_STRLEN_MAX];
    char gateway[IP4ADDR_STRLEN_MAX];
    uint8_t mask[NETWORK_CONFIG_IPV4_LEN];

    LOCK_TCPIP_CORE();
    ip4addr_ntoa_r(netif_ip4_addr(netif), address, sizeof(address));
    ip4addr_ntoa_r(netif_ip4_gw(netif), gateway, sizeof(gateway));
    from_ip4(netif_ip4_netmask(netif), mask);
    UNLOCK_TCPIP_CORE();
    CONSOLE_INFO(NET, "IPv4 address %s/%u, gateway %s", address,
                 (unsigned)network_config_netmask_to_prefix(mask), gateway);
}

int32_t network_init(void)
{
    s_lock = xSemaphoreCreateMutexStatic(&s_lock_storage);
    if (s_lock == NULL) {
        CONSOLE_ERROR(NET, "Failed to create the lock");
        return -1;
    }
    /* Best effort: without the MAC the default hostname ends in 000000. */
    if (platform_get_mac(s_mac) != 0) {
        memset(s_mac, 0, sizeof(s_mac));
    }
    network_config_reset(&s_stored, s_mac);
    s_prepared = s_stored;
    s_running = s_stored;
    memset(&s_prepared_pool, 0, sizeof(s_prepared_pool));
    memset(&s_running_pool, 0, sizeof(s_running_pool));
    s_netif = NULL;
    s_state = NETWORK_IPV4_STATE_DOWN;
    return 0;
}

int32_t network_prepare(network_link_t link, const char **why)
{
    lock();
    network_config_pool_t pool;
    int32_t err = network_config_check(&s_stored, link, &pool, why);
    if (err == 0) {
        s_prepared = s_stored;
        s_prepared_pool = pool;
    }
    unlock();
    return err;
}

void network_set_link_up(struct netif *netif)
{
    ip4_addr_t address;
    ip4_addr_t netmask;
    ip4_addr_t gateway;
    ip_addr_t dns;
    uint8_t mask_bytes[NETWORK_CONFIG_IPV4_LEN];

    if (netif == NULL) {
        return;
    }
    lock();
    s_running = s_prepared;
    s_running_pool = s_prepared_pool;
    s_netif = netif;
    s_link_generation++;
    const network_config_t config = s_running;
    const network_config_pool_t pool = s_running_pool;
    unlock();

    LOCK_TCPIP_CORE();
    /* lwIP keeps the pointer: s_running.hostname does not change while the
     * link is up. */
    netif_set_hostname(netif, s_running.hostname);
    netif_set_default(netif);
    UNLOCK_TCPIP_CORE();

    switch (config.ipv4_mode) {
    case NETWORK_IPV4_MODE_AUTO: {
        set_state(NETWORK_IPV4_STATE_CONFIGURING);
        LOCK_TCPIP_CORE();
        /* The DHCP client asks again until it gets an address, and sends
         * the hostname (option 12). */
        err_t err = dhcp_start(netif);
        UNLOCK_TCPIP_CORE();
        if (err != ERR_OK) {
            CONSOLE_ERROR(NET, "DHCP client not started (%d)", err);
        }
        break;
    }
    case NETWORK_IPV4_MODE_STATIC:
    case NETWORK_IPV4_MODE_SERVER:
        to_ip4(config.static_address, &address);
        network_config_prefix_to_netmask(config.static_prefix_len, mask_bytes);
        to_ip4(mask_bytes, &netmask);
        to_ip4(config.static_gateway, &gateway);
        ip_addr_set_zero_ip4(&dns);
        to_ip4(config.static_dns, ip_2_ip4(&dns));
        LOCK_TCPIP_CORE();
        netif_set_addr(netif, &address, &netmask, &gateway);
        /* 0.0.0.0 for none */
        dns_setserver(0, &dns);
        UNLOCK_TCPIP_CORE();
        report_up(netif);
        if (config.ipv4_mode == NETWORK_IPV4_MODE_SERVER) {
            start_dhcp_server(netif, &config, &pool);
        }
        set_state(NETWORK_IPV4_STATE_UP);
        break;
    case NETWORK_IPV4_MODE_DISABLED:
    default:
        break;
    }
}

void network_set_link_down(void)
{
    lock();
    struct netif *netif = s_netif;
    const uint8_t mode = s_running.ipv4_mode;
    s_netif = NULL;
    s_link_generation++;
    unlock();
    if (netif == NULL) {
        return;
    }

    if (mode == NETWORK_IPV4_MODE_SERVER) {
        dhcpserver_stop();
    }
    LOCK_TCPIP_CORE();
    if (mode == NETWORK_IPV4_MODE_AUTO) {
        dhcp_release_and_stop(netif);
    }
    netif_set_addr(netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
    /* A DHCP lease may have set DNS servers */
    for (u8_t i = 0; i < DNS_MAX_SERVERS; i++) {
        dns_setserver(i, NULL);
    }
    UNLOCK_TCPIP_CORE();
    set_state(NETWORK_IPV4_STATE_DOWN);
}

void network_handle_address_change(void)
{
    lock();
    struct netif *netif = s_netif;
    const uint32_t generation = s_link_generation;
    const uint8_t mode = s_running.ipv4_mode;
    const uint8_t state = s_state;
    unlock();
    if (netif == NULL || mode != NETWORK_IPV4_MODE_AUTO) {
        return;
    }

    LOCK_TCPIP_CORE();
    const bool has_address = !ip4_addr_isany(netif_ip4_addr(netif));
    UNLOCK_TCPIP_CORE();
    /* wifi.connect and wifi.disconnect may take the link down meanwhile, in
     * the API Service task: the state then stays as they set it. */
    if (has_address && state != NETWORK_IPV4_STATE_UP) {
        if (set_state_on_link(generation, NETWORK_IPV4_STATE_UP)) {
            report_up(netif);
        }
    } else if (!has_address && state == NETWORK_IPV4_STATE_UP) {
        if (set_state_on_link(generation, NETWORK_IPV4_STATE_CONFIGURING)) {
            CONSOLE_WARN(NET, "IPv4 address lost");
        }
    }
}

bool network_get_ready(void)
{
    lock();
    bool ready = s_state == NETWORK_IPV4_STATE_UP;
    unlock();
    return ready;
}

uint32_t network_get_link_generation(void)
{
    lock();
    uint32_t generation = s_link_generation;
    unlock();
    return generation;
}

struct netif *network_get_netif(void)
{
    lock();
    struct netif *netif = s_netif;
    unlock();
    return netif;
}

int32_t network_get_hostname(char *hostname, size_t size)
{
    if (hostname == NULL || size <= NETWORK_CONFIG_HOSTNAME_MAX_LEN) {
        return -EINVAL;
    }
    lock();
    strcpy(hostname, s_netif != NULL ? s_running.hostname : s_stored.hostname);
    unlock();
    return 0;
}

/* Internal: the paths of network_api.c */

void network_lock_stored(network_config_t **config, const uint8_t **mac)
{
    lock();
    *config = &s_stored;
    *mac = s_mac;
}

void network_unlock_stored(void)
{
    unlock();
}

int32_t network_get_status(network_status_t *status)
{
    if (status == NULL) {
        return -EINVAL;
    }
    memset(status, 0, sizeof(*status));
    lock();
    struct netif *netif = s_netif;
    status->state = s_state;
    unlock();
    if (netif == NULL || status->state != NETWORK_IPV4_STATE_UP) {
        return 0;
    }

    uint8_t mask[NETWORK_CONFIG_IPV4_LEN];
    LOCK_TCPIP_CORE();
    from_ip4(netif_ip4_addr(netif), status->address);
    from_ip4(netif_ip4_netmask(netif), mask);
    from_ip4(netif_ip4_gw(netif), status->gateway);
    const ip_addr_t *dns = dns_getserver(0);
    if (dns != NULL && IP_IS_V4(dns)) {
        from_ip4(ip_2_ip4(dns), status->dns);
    }
    UNLOCK_TCPIP_CORE();
    status->prefix_len = network_config_netmask_to_prefix(mask);
    return 0;
}

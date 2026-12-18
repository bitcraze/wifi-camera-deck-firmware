/* The paths of the bitcraze.network contract, 1.0, at the namespace network.
 * The settings are staged: a SET stores a value and checks it alone, and
 * wifi.connect applies them all, see network_prepare(). */

#include "network.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include "apiservice.h"
#include "network_config.h"
#include "network_internal.h"

/* Trusted-write, like bitcraze.wifi: wifi.connect applies these settings, so
 * a radio client must not stage them for it. */
APISERVICE_CONTRACT("network", "bitcraze.network", 1, 0, APISERVICE_TRUSTED_WRITE);

/* The stored settings that are an IPv4 address */
typedef enum {
    ADDRESS_STATIC_ADDRESS,
    ADDRESS_STATIC_GATEWAY,
    ADDRESS_STATIC_DNS,
    ADDRESS_DHCP_FIRST,
} stored_address_t;

static uint8_t *stored_address(network_config_t *config, stored_address_t which)
{
    switch (which) {
    case ADDRESS_STATIC_ADDRESS:
        return config->static_address;
    case ADDRESS_STATIC_GATEWAY:
        return config->static_gateway;
    case ADDRESS_STATIC_DNS:
        return config->static_dns;
    case ADDRESS_DHCP_FIRST:
    default:
        return config->dhcp_first;
    }
}

static uint8_t get_hostname(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static char s_hostname[NETWORK_CONFIG_HOSTNAME_MAX_LEN + 1];
    network_config_t *config;
    const uint8_t *mac;

    (void)ctx;
    network_lock_stored(&config, &mac);
    strcpy(s_hostname, config->hostname);
    network_unlock_stored();
    out->data = (const uint8_t *)s_hostname;
    out->len = strlen(s_hostname);
    return 0;
}

static uint8_t set_hostname(void *ctx, const apiservice_value_t *in)
{
    network_config_t *config;
    const uint8_t *mac;

    (void)ctx;
    network_lock_stored(&config, &mac);
    int32_t err = network_config_set_hostname(config, (const char *)in->data, in->len, mac);
    network_unlock_stored();
    if (err != 0) {
        apiservice_error_detail("1 to %u letters, digits or hyphens, no hyphen at the ends",
                                (unsigned)NETWORK_CONFIG_HOSTNAME_MAX_LEN);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return 0;
}

static uint8_t get_mode(const void *ctx, apiservice_value_t *out)
{
    network_config_t *config;
    const uint8_t *mac;

    (void)ctx;
    network_lock_stored(&config, &mac);
    out->u8 = config->ipv4_mode;
    network_unlock_stored();
    return 0;
}

static uint8_t set_mode(void *ctx, const apiservice_value_t *in)
{
    network_config_t *config;
    const uint8_t *mac;

    (void)ctx;
    if (in->u8 >= NETWORK_IPV4_MODE_COUNT) {
        apiservice_error_detail("0 disabled, 1 auto, 2 static, 3 server");
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    network_lock_stored(&config, &mac);
    config->ipv4_mode = in->u8;
    network_unlock_stored();
    return 0;
}

static uint8_t get_stored_address(stored_address_t which, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_address[NETWORK_CONFIG_IPV4_LEN];
    network_config_t *config;
    const uint8_t *mac;

    network_lock_stored(&config, &mac);
    memcpy(s_address, stored_address(config, which), sizeof(s_address));
    network_unlock_stored();
    out->data = s_address;
    out->len = sizeof(s_address);
    return 0;
}

static uint8_t set_stored_address(stored_address_t which, const apiservice_value_t *in)
{
    network_config_t *config;
    const uint8_t *mac;

    if (in->len != NETWORK_CONFIG_IPV4_LEN) {
        apiservice_error_detail("an IPv4 address is 4 bytes");
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    network_lock_stored(&config, &mac);
    memcpy(stored_address(config, which), in->data, NETWORK_CONFIG_IPV4_LEN);
    network_unlock_stored();
    return 0;
}

/* The get and set functions of one stored address */
#define STORED_ADDRESS_FNS(name_, which_)                                     \
    static uint8_t get_##name_(const void *ctx, apiservice_value_t *out)      \
    {                                                                         \
        (void)ctx;                                                            \
        return get_stored_address(which_, out);                               \
    }                                                                         \
    static uint8_t set_##name_(void *ctx, const apiservice_value_t *in)       \
    {                                                                         \
        (void)ctx;                                                            \
        return set_stored_address(which_, in);                                \
    }

STORED_ADDRESS_FNS(static_address, ADDRESS_STATIC_ADDRESS)
STORED_ADDRESS_FNS(static_gateway, ADDRESS_STATIC_GATEWAY)
STORED_ADDRESS_FNS(static_dns, ADDRESS_STATIC_DNS)
STORED_ADDRESS_FNS(dhcp_first, ADDRESS_DHCP_FIRST)

static uint8_t get_prefix_len(const void *ctx, apiservice_value_t *out)
{
    network_config_t *config;
    const uint8_t *mac;

    (void)ctx;
    network_lock_stored(&config, &mac);
    out->u8 = config->static_prefix_len;
    network_unlock_stored();
    return 0;
}

static uint8_t set_prefix_len(void *ctx, const apiservice_value_t *in)
{
    network_config_t *config;
    const uint8_t *mac;

    (void)ctx;
    if (in->u8 > NETWORK_CONFIG_PREFIX_LEN_MAX) {
        apiservice_error_detail("0 to %u", (unsigned)NETWORK_CONFIG_PREFIX_LEN_MAX);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    network_lock_stored(&config, &mac);
    config->static_prefix_len = in->u8;
    network_unlock_stored();
    return 0;
}

static uint8_t get_dhcp_count(const void *ctx, apiservice_value_t *out)
{
    network_config_t *config;
    const uint8_t *mac;

    (void)ctx;
    network_lock_stored(&config, &mac);
    out->u8 = config->dhcp_count;
    network_unlock_stored();
    return 0;
}

static uint8_t set_dhcp_count(void *ctx, const apiservice_value_t *in)
{
    network_config_t *config;
    const uint8_t *mac;

    (void)ctx;
    network_lock_stored(&config, &mac);
    config->dhcp_count = in->u8;
    network_unlock_stored();
    return 0;
}

/* The status paths */

typedef enum {
    STATUS_ADDRESS,
    STATUS_GATEWAY,
    STATUS_DNS,
} status_address_t;

static uint8_t get_state(const void *ctx, apiservice_value_t *out)
{
    network_status_t status;

    (void)ctx;
    if (network_get_status(&status) != 0) {
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    out->u8 = status.state;
    return 0;
}

static uint8_t get_status_address(status_address_t which, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_address[NETWORK_CONFIG_IPV4_LEN];
    network_status_t status;

    if (network_get_status(&status) != 0) {
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    switch (which) {
    case STATUS_ADDRESS:
        memcpy(s_address, status.address, sizeof(s_address));
        break;
    case STATUS_GATEWAY:
        memcpy(s_address, status.gateway, sizeof(s_address));
        break;
    case STATUS_DNS:
    default:
        memcpy(s_address, status.dns, sizeof(s_address));
        break;
    }
    out->data = s_address;
    out->len = sizeof(s_address);
    return 0;
}

static uint8_t get_address(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_status_address(STATUS_ADDRESS, out);
}

static uint8_t get_gateway(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_status_address(STATUS_GATEWAY, out);
}

static uint8_t get_dns(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_status_address(STATUS_DNS, out);
}

static uint8_t get_status_prefix_len(const void *ctx, apiservice_value_t *out)
{
    network_status_t status;

    (void)ctx;
    if (network_get_status(&status) != 0) {
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    out->u8 = status.prefix_len;
    return 0;
}

APISERVICE_STATE_FN("network.hostname", APISERVICE_VALUE_TYPE_STRING, get_hostname, set_hostname);
APISERVICE_STATE_FN("network.ipv4.mode", APISERVICE_VALUE_TYPE_U8, get_mode, set_mode);
APISERVICE_STATE_FN("network.ipv4.static_address", APISERVICE_VALUE_TYPE_BYTES, get_static_address, set_static_address);
APISERVICE_STATE_FN("network.ipv4.static_prefix_len", APISERVICE_VALUE_TYPE_U8, get_prefix_len, set_prefix_len);
APISERVICE_STATE_FN("network.ipv4.static_gateway", APISERVICE_VALUE_TYPE_BYTES, get_static_gateway, set_static_gateway);
APISERVICE_STATE_FN("network.ipv4.static_dns", APISERVICE_VALUE_TYPE_BYTES, get_static_dns, set_static_dns);
APISERVICE_STATE_FN("network.ipv4.dhcp_first", APISERVICE_VALUE_TYPE_BYTES, get_dhcp_first, set_dhcp_first);
APISERVICE_STATE_FN("network.ipv4.dhcp_count", APISERVICE_VALUE_TYPE_U8, get_dhcp_count, set_dhcp_count);
APISERVICE_STATE_FN("network.ipv4.state", APISERVICE_VALUE_TYPE_U8, get_state, NULL);
APISERVICE_STATE_FN("network.ipv4.address", APISERVICE_VALUE_TYPE_BYTES, get_address, NULL);
APISERVICE_STATE_FN("network.ipv4.prefix_len", APISERVICE_VALUE_TYPE_U8, get_status_prefix_len, NULL);
APISERVICE_STATE_FN("network.ipv4.gateway", APISERVICE_VALUE_TYPE_BYTES, get_gateway, NULL);
APISERVICE_STATE_FN("network.ipv4.dns", APISERVICE_VALUE_TYPE_BYTES, get_dns, NULL);

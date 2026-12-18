/* The paths of the bitcraze.wifi contract, 0.1, at the namespace wifi. The
 * settings are staged: a SET stores a value and checks it alone, and
 * wifi.connect applies them, with the settings of bitcraze.network. */

#include "wifi.h"

#include <errno.h>
#include <stdint.h>

#include "apiservice.h"
#include "wifi_conn.h"
#include "wifi_country.h"
#include "wifi_scan.h"

/* Trusted-write: the Crazyflie serves SET and CMD under wifi over USB only,
 * so that a radio client cannot move the deck to another network. */
APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 0, 1, APISERVICE_TRUSTED_WRITE);

static uint8_t cmd_scan(const apiservice_value_t *arg, apiservice_value_t *out)
{
    (void)arg;
    (void)out;
    switch (wifi_start_scan()) {
    case 0:
        return 0;
    case -EIO:
        return APISERVICE_ERROR_INTERNAL_ERROR;
    case -EBUSY:
        apiservice_error_detail("a scan is running");
        return APISERVICE_ERROR_BUSY;
    case -EAGAIN:
        apiservice_error_detail("WiFi busy, try again");
        return APISERVICE_ERROR_BUSY;
    case -EPERM:
        apiservice_error_detail("no scan while deck is connecting or connected, disconnect first");
        return APISERVICE_ERROR_COMMAND_REJECTED;
    default:
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
}

static uint8_t get_scan_state(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return wifi_get_scan_state(&out->u8) == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

static uint8_t get_scan_count(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return wifi_get_scan_count(&out->u8) == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

static uint8_t cmd_scan_result(const apiservice_value_t *arg, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_result[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len = 0;

    switch (wifi_get_scan_result(arg->u8, s_result, sizeof(s_result), &len)) {
    case 0:
        out->data = s_result;
        out->len = len;
        return 0;
    case -EAGAIN:
        apiservice_error_detail("no scan result");
        return APISERVICE_ERROR_COMMAND_REJECTED;
    case -ERANGE:
        apiservice_error_detail("index out of range");
        return APISERVICE_ERROR_INVALID_VALUE;
    default:
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
}

APISERVICE_CMD("wifi.scan", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd_scan);
APISERVICE_STATE_FN("wifi.scan_state", APISERVICE_VALUE_TYPE_U8, get_scan_state, NULL);
APISERVICE_STATE_FN("wifi.scan_count", APISERVICE_VALUE_TYPE_U8, get_scan_count, NULL);
APISERVICE_CMD("wifi.scan_result", APISERVICE_VALUE_TYPE_U8, APISERVICE_VALUE_TYPE_BYTES, cmd_scan_result);

static uint8_t get_mode(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return wifi_get_mode(&out->u8) == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

static uint8_t set_mode(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (wifi_set_mode(in->u8) != 0) {
        apiservice_error_detail("0 station, 1 access point");
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return 0;
}

static uint8_t set_ssid(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (wifi_set_ssid(in->data, in->len) != 0) {
        apiservice_error_detail("SSID must be 0 to %d bytes", WIFI_CONN_SSID_MAX_LEN);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return 0;
}

static uint8_t get_ssid(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_ssid[WIFI_CONN_SSID_MAX_LEN];
    size_t len = 0;

    if (wifi_get_ssid(s_ssid, sizeof(s_ssid), &len) != 0) {
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    out->data = s_ssid;
    out->len = len;
    return 0;
}

static uint8_t set_password(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (wifi_set_password((const char *)in->data, in->len) != 0) {
        apiservice_error_detail("password must be empty or %d to %d printable ASCII characters",
                                WIFI_CONN_PASSWORD_MIN_LEN, WIFI_CONN_PASSWORD_MAX_LEN);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return 0;
}

static uint8_t get_ap_channel(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return wifi_get_ap_channel(&out->u8) == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

static uint8_t set_ap_channel(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (wifi_set_ap_channel(in->u8) != 0) {
        apiservice_error_detail("channel must be %u to %u", (unsigned)WIFI_CONN_AP_CHANNEL_MIN,
                                (unsigned)WIFI_CONN_AP_CHANNEL_MAX);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return 0;
}

static uint8_t get_country(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static char s_country[WIFI_COUNTRY_CODE_LEN];

    (void)ctx;
    if (wifi_get_country(s_country) != 0) {
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    out->data = (const uint8_t *)s_country;
    out->len = sizeof(s_country);
    return 0;
}

static uint8_t set_country(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (wifi_set_country((const char *)in->data, in->len) != 0) {
        apiservice_error_detail("country code not in the list of the contract");
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return 0;
}

static uint8_t cmd_connect(const apiservice_value_t *arg, apiservice_value_t *out)
{
    const char *why = NULL;

    (void)arg;
    (void)out;
    switch (wifi_connect(&why)) {
    case 0:
        return 0;
    case -ENOENT:
    case -EINVAL:
        apiservice_error_detail("%s", why != NULL ? why : "settings cannot be applied");
        return APISERVICE_ERROR_COMMAND_REJECTED;
    case -EAGAIN:
        apiservice_error_detail("WiFi not started yet, try again");
        return APISERVICE_ERROR_BUSY;
    default:
        apiservice_error_detail("the WiFi could not start the join");
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
}

static uint8_t cmd_disconnect(const apiservice_value_t *arg, apiservice_value_t *out)
{
    (void)arg;
    (void)out;
    return wifi_disconnect() == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

static uint8_t get_state(const void *ctx, apiservice_value_t *out)
{
    wifi_conn_state_t state;

    (void)ctx;
    if (wifi_get_state(&state) != 0) {
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    out->u8 = (uint8_t)state;
    return 0;
}

static uint8_t get_fail_reason(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return wifi_get_fail_reason(&out->u8) == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

static uint8_t get_rssi(const void *ctx, apiservice_value_t *out)
{
    int rssi = 0;

    (void)ctx;
    /* 0 when not connected */
    if (wifi_get_rssi(&rssi) != 0 || rssi < INT8_MIN || rssi > INT8_MAX) {
        rssi = 0;
    }
    out->i8 = (int8_t)rssi;
    return 0;
}

static uint8_t get_channel(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return wifi_get_channel(&out->u8) == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

static uint8_t get_channel_width(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return wifi_get_channel_width(&out->u8, NULL) == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

static uint8_t get_center_freq(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return wifi_get_channel_width(NULL, &out->u16) == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

static uint8_t get_bssid(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_bssid[WIFI_MAC_LEN];

    (void)ctx;
    /* Zeros when it cannot be read */
    (void)wifi_get_bssid(s_bssid);
    out->data = s_bssid;
    out->len = sizeof(s_bssid);
    return 0;
}

static uint8_t get_mac(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_mac[WIFI_MAC_LEN];

    (void)ctx;
    if (wifi_get_mac(s_mac) != 0) {
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    out->data = s_mac;
    out->len = sizeof(s_mac);
    return 0;
}

static uint8_t get_ap_clients(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return wifi_get_ap_clients(&out->u8) == 0 ? 0 : APISERVICE_ERROR_INTERNAL_ERROR;
}

APISERVICE_STATE_FN("wifi.mode", APISERVICE_VALUE_TYPE_U8, get_mode, set_mode);
APISERVICE_STATE_FN("wifi.ssid", APISERVICE_VALUE_TYPE_BYTES, get_ssid, set_ssid);
APISERVICE_STATE_FN("wifi.password", APISERVICE_VALUE_TYPE_STRING, NULL, set_password);
APISERVICE_STATE_FN("wifi.ap_channel", APISERVICE_VALUE_TYPE_U8, get_ap_channel, set_ap_channel);
APISERVICE_STATE_FN("wifi.country", APISERVICE_VALUE_TYPE_STRING, get_country, set_country);
APISERVICE_CMD("wifi.connect", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd_connect);
APISERVICE_CMD("wifi.disconnect", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd_disconnect);
APISERVICE_STATE_FN("wifi.state", APISERVICE_VALUE_TYPE_U8, get_state, NULL);
APISERVICE_STATE_FN("wifi.fail_reason", APISERVICE_VALUE_TYPE_U8, get_fail_reason, NULL);
APISERVICE_STATE_FN("wifi.rssi", APISERVICE_VALUE_TYPE_I8, get_rssi, NULL);
APISERVICE_STATE_FN("wifi.channel", APISERVICE_VALUE_TYPE_U8, get_channel, NULL);
APISERVICE_STATE_FN("wifi.channel_width", APISERVICE_VALUE_TYPE_U8, get_channel_width, NULL);
APISERVICE_STATE_FN("wifi.center_freq", APISERVICE_VALUE_TYPE_U16, get_center_freq, NULL);
APISERVICE_STATE_FN("wifi.bssid", APISERVICE_VALUE_TYPE_BYTES, get_bssid, NULL);
APISERVICE_STATE_FN("wifi.mac", APISERVICE_VALUE_TYPE_BYTES, get_mac, NULL);
APISERVICE_STATE_FN("wifi.ap_clients", APISERVICE_VALUE_TYPE_U8, get_ap_clients, NULL);

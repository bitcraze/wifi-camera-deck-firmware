#include "wifi.h"

#include <errno.h>
#include <stdint.h>

#include "apiservice.h"
#include "wifi_conn.h"
#include "wifi_scan.h"

static uint8_t cmd_scan(const apiservice_value_t *arg, apiservice_value_t *out)
{
    (void)arg;
    (void)out;
    switch (wifi_start_scan()) {
    case 0:
        return 0;
    case -EBUSY:
        apiservice_error_detail("a scan is running");
        return APISERVICE_ERROR_BUSY;
    case -EAGAIN:
        apiservice_error_detail("WiFi busy, try again");
        return APISERVICE_ERROR_BUSY;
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

static uint8_t set_ssid(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (wifi_set_ssid(in->data, in->len) != 0) {
        apiservice_error_detail("SSID must be 1 to %d bytes", WIFI_CONN_SSID_MAX_LEN);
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
        apiservice_error_detail("password must be empty or %d to %d bytes", WIFI_CONN_PASSWORD_MIN_LEN,
                                WIFI_CONN_PASSWORD_MAX_LEN);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return 0;
}

static uint8_t cmd_connect(const apiservice_value_t *arg, apiservice_value_t *out)
{
    (void)arg;
    (void)out;
    switch (wifi_connect()) {
    case 0:
        return 0;
    case -ENOENT:
        apiservice_error_detail("no SSID set");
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

/* One of the addresses of wifi_get_ip_info(), 4 bytes. */
static uint8_t get_ip_info_field(size_t field, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_addr[4][4];

    if (wifi_get_ip_info(s_addr[0], s_addr[1], s_addr[2], s_addr[3]) != 0) {
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    out->data = s_addr[field];
    out->len = sizeof(s_addr[field]);
    return 0;
}

static uint8_t get_ip(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_ip_info_field(0, out);
}

static uint8_t get_netmask(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_ip_info_field(1, out);
}

static uint8_t get_gateway(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_ip_info_field(2, out);
}

static uint8_t get_dns(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_ip_info_field(3, out);
}

APISERVICE_STATE_FN("wifi.ssid", APISERVICE_VALUE_TYPE_BYTES, get_ssid, set_ssid);
APISERVICE_STATE_FN("wifi.password", APISERVICE_VALUE_TYPE_STRING, NULL, set_password);
APISERVICE_CMD("wifi.connect", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd_connect);
APISERVICE_CMD("wifi.disconnect", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd_disconnect);
APISERVICE_STATE_FN("wifi.state", APISERVICE_VALUE_TYPE_U8, get_state, NULL);
APISERVICE_STATE_FN("wifi.fail_reason", APISERVICE_VALUE_TYPE_U8, get_fail_reason, NULL);
APISERVICE_STATE_FN("wifi.ip", APISERVICE_VALUE_TYPE_BYTES, get_ip, NULL);
APISERVICE_STATE_FN("wifi.netmask", APISERVICE_VALUE_TYPE_BYTES, get_netmask, NULL);
APISERVICE_STATE_FN("wifi.gateway", APISERVICE_VALUE_TYPE_BYTES, get_gateway, NULL);
APISERVICE_STATE_FN("wifi.dns", APISERVICE_VALUE_TYPE_BYTES, get_dns, NULL);

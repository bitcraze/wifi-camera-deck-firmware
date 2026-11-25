#include "wifi.h"

#include <errno.h>
#include <stdint.h>

#include "apiservice.h"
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

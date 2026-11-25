#include "wifi_scan.h"

#include <errno.h>
#include <string.h>

void wifi_scan_list_init(wifi_scan_list_t *list)
{
    memset(list, 0, sizeof(*list));
    list->state = WIFI_SCAN_STATE_IDLE;
}

int32_t wifi_scan_list_begin(wifi_scan_list_t *list, uint32_t now_ms)
{
    if (list->state == WIFI_SCAN_STATE_SCANNING &&
        (uint32_t)(now_ms - list->started_ms) < WIFI_SCAN_TIMEOUT_MS) {
        return -EBUSY;
    }
    list->state = WIFI_SCAN_STATE_SCANNING;
    list->started_ms = now_ms;
    list->count = 0;
    return 0;
}

void wifi_scan_list_add(wifi_scan_list_t *list, const uint8_t *ssid, size_t ssid_len, int8_t rssi,
                        uint8_t channel, uint8_t auth, const uint8_t bssid[WIFI_SCAN_BSSID_LEN])
{
    if (list->state != WIFI_SCAN_STATE_SCANNING || list->count >= WIFI_SCAN_MAX_APS) {
        return;
    }
    if (ssid_len > WIFI_SCAN_SSID_MAX_LEN) {
        ssid_len = WIFI_SCAN_SSID_MAX_LEN;
    }
    wifi_scan_ap_t *ap = &list->aps[list->count];
    memset(ap, 0, sizeof(*ap));
    ap->ssid_len = (uint8_t)ssid_len;
    if (ssid_len > 0) {
        memcpy(ap->ssid, ssid, ssid_len);
    }
    ap->rssi = rssi;
    ap->channel = channel;
    ap->auth = auth;
    memcpy(ap->bssid, bssid, WIFI_SCAN_BSSID_LEN);
    list->count++;
}

bool wifi_scan_list_finish(wifi_scan_list_t *list)
{
    if (list->state != WIFI_SCAN_STATE_SCANNING) {
        return false;
    }
    list->state = WIFI_SCAN_STATE_DONE;
    return true;
}

bool wifi_scan_list_fail(wifi_scan_list_t *list)
{
    if (list->state != WIFI_SCAN_STATE_SCANNING) {
        return false;
    }
    list->state = WIFI_SCAN_STATE_FAILED;
    list->count = 0;
    return true;
}

int32_t wifi_scan_list_encode(const wifi_scan_list_t *list, size_t index, uint8_t *buf, size_t size,
                              size_t *len)
{
    if (size < WIFI_SCAN_RESULT_MAX_BYTES) {
        return -EINVAL;
    }
    if (list->state != WIFI_SCAN_STATE_DONE) {
        return -EAGAIN;
    }
    if (index >= list->count) {
        return -ERANGE;
    }
    const wifi_scan_ap_t *ap = &list->aps[index];
    size_t n = 0;
    buf[n++] = ap->ssid_len;
    memcpy(&buf[n], ap->ssid, ap->ssid_len);
    n += ap->ssid_len;
    buf[n++] = (uint8_t)ap->rssi;
    buf[n++] = ap->channel;
    buf[n++] = ap->auth;
    memcpy(&buf[n], ap->bssid, WIFI_SCAN_BSSID_LEN);
    n += WIFI_SCAN_BSSID_LEN;
    *len = n;
    return 0;
}

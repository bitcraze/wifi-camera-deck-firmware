#pragma once

/* The part of the SDK's wifi_mgmr_ext.h that wifi_scan.c uses. The real
 * header pulls in the WiFi firmware headers, which do not build on the host.
 * Keep the types in sync with
 * deps/QCCSDK-QCC74x/components/wireless/wifi6/qcc74x_fhost/include/wifi_mgmr_ext.h */

#include <stdbool.h>
#include <stdint.h>

#define MGMR_SSID_LEN 32
#define MAX_FIXED_CHANNELS_LIMIT 14

typedef struct wifi_mgmr_scan_item {
    uint32_t mode;
    uint32_t timestamp_lastseen;
    int ssid_len;
    uint8_t channel;
    int8_t rssi;
    char ssid[32];
    char ssid_tail[1];
    uint8_t bssid[6];
    int8_t ppm_abs;
    int8_t ppm_rel;
    uint8_t auth;
    uint8_t cipher;
    uint8_t is_used;
    uint8_t wps;
    uint8_t best_antenna;
} wifi_mgmr_scan_item_t;

typedef struct wifi_mgmr_scan_params {
    uint8_t ssid_length;
    uint8_t ssid_array[MGMR_SSID_LEN];
    uint8_t bssid[6];
    uint8_t bssid_set_flag;
    int channels_cnt;
    uint8_t channels[MAX_FIXED_CHANNELS_LIMIT];
    uint32_t duration;
    bool passive;
} wifi_mgmr_scan_params_t;

typedef void (*scan_item_cb_t)(void *env, void *arg, wifi_mgmr_scan_item_t *item);

int wifi_mgmr_sta_scan(const wifi_mgmr_scan_params_t *config);
int wifi_mgmr_scan_ap_all(void *env, void *arg, scan_item_cb_t cb);

#pragma once

/* The part of the SDK's wifi_mgmr_ext.h that wifi_scan.c and wifi_conn.c
 * use. The real
 * header pulls in the WiFi firmware headers, which do not build on the host.
 * Keep the types in sync with
 * deps/QCCSDK-QCC74x/components/wireless/wifi6/qcc74x_fhost/include/wifi_mgmr_ext.h */

#include <stdbool.h>
#include <stdint.h>

#define MGMR_SSID_LEN 32
#define MGMR_KEY_LEN 64
#define MGMR_BSSID_LEN 18
#define MGMR_AKM_LEN 15
#define MAX_FIXED_CHANNELS_LIMIT 14

#define CODE_WIFI_ON_INIT_DONE 1
#define CODE_WIFI_ON_MGMR_DONE 2
#define CODE_WIFI_ON_CONNECTED 4
#define CODE_WIFI_ON_DISCONNECT 5
#define CODE_WIFI_ON_GOT_IP 7
#define CODE_WIFI_ON_CONNECTING 8
#define CODE_WIFI_ON_SCAN_DONE 9
#define CODE_WIFI_ON_LOST_IP 26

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

typedef struct wifi_mgmr_sta_connect_params {
    char ssid[MGMR_SSID_LEN];
    uint8_t ssid_tail[1];
    char key[MGMR_KEY_LEN];
    char key_tail[1];
    uint8_t ssid_len;
    uint8_t key_len;
    char bssid_str[MGMR_BSSID_LEN];
    char akm_str[MGMR_AKM_LEN];
    uint8_t akm_len;
    uint16_t freq1;
    uint16_t freq2;
    uint8_t pmf_cfg;
    uint8_t use_dhcp;
    uint8_t listen_interval;
    uint8_t scan_mode;
    uint8_t quick_connect;
    int timeout_ms;
    int wpa_flags;
} wifi_mgmr_sta_connect_params_t;

int wifi_mgmr_sta_connect(const wifi_mgmr_sta_connect_params_t *config);
int wifi_sta_disconnect(void);
int wifi_mgmr_sta_autoconnect_enable(void);
int wifi_mgmr_sta_autoconnect_disable(void);

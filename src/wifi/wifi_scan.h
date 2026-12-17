#pragma once

/* WiFi scan: starts scans in the SDK, collects the APs found into a result
 * list, and serves the list to the public wrappers in wifi.c. Internal header
 * of the wifi module.
 *
 * The wifi_scan_list_*() functions handle the list itself, and leave the
 * locking to the caller. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wifi_channel.h"

#define WIFI_SCAN_MAX_APS 50
#define WIFI_SCAN_SSID_MAX_LEN 32
#define WIFI_SCAN_BSSID_LEN 6

/* ssid_len, ssid, rssi, channel, auth, bssid, channel_width, center_freq */
#define WIFI_SCAN_RESULT_MAX_BYTES (1 + WIFI_SCAN_SSID_MAX_LEN + 1 + 1 + 1 + WIFI_SCAN_BSSID_LEN + 1 + 2)

/* A scan that has not finished after this long is considered lost, and a new
 * scan may be started. */
#define WIFI_SCAN_TIMEOUT_MS 10000u

typedef enum {
    WIFI_SCAN_STATE_IDLE = 0,
    WIFI_SCAN_STATE_SCANNING = 1,
    WIFI_SCAN_STATE_DONE = 2,
    WIFI_SCAN_STATE_FAILED = 3,
} wifi_scan_state_t;

typedef struct {
    uint8_t ssid_len;  // 0 for a hidden network
    uint8_t ssid[WIFI_SCAN_SSID_MAX_LEN];
    int8_t rssi;
    uint8_t channel;
    uint8_t auth;
    uint8_t bssid[WIFI_SCAN_BSSID_LEN];
    wifi_channel_t wide;  // the whole channel, zeros if not known
} wifi_scan_ap_t;

typedef struct {
    uint8_t state;        // a wifi_scan_state_t
    uint32_t started_ms;  // when the running scan was started
    size_t count;
    wifi_scan_ap_t aps[WIFI_SCAN_MAX_APS];
} wifi_scan_list_t;

/**
 * @brief Set the list to idle and empty.
 */
void wifi_scan_list_init(wifi_scan_list_t *list);

/**
 * @brief Start a new scan: empty the list and set it to scanning.
 *
 * @param now_ms The current time in milliseconds, may wrap.
 *
 * @return 0, or -EBUSY if a scan started less than WIFI_SCAN_TIMEOUT_MS ago
 *         is still running.
 */
int32_t wifi_scan_list_begin(wifi_scan_list_t *list, uint32_t now_ms);

/**
 * @brief Add an AP to a scanning list.
 *
 * Ignored when the list is not scanning, or full. An SSID longer than
 * WIFI_SCAN_SSID_MAX_LEN is cut.
 *
 * @param channel The primary channel.
 * @param wide    The whole channel, zeros if not known.
 */
void wifi_scan_list_add(wifi_scan_list_t *list, const uint8_t *ssid, size_t ssid_len, int8_t rssi,
                        uint8_t channel, uint8_t auth, const uint8_t bssid[WIFI_SCAN_BSSID_LEN],
                        wifi_channel_t wide);

/**
 * @brief Set a scanning list to done. Ignored when the list is not scanning.
 *
 * @return true if the state changed.
 */
bool wifi_scan_list_finish(wifi_scan_list_t *list);

/**
 * @brief Set a scanning list to failed and empty it. Ignored when the list is
 * not scanning.
 *
 * @return true if the state changed.
 */
bool wifi_scan_list_fail(wifi_scan_list_t *list);

/**
 * @brief Encode one AP of a done list.
 *
 * The encoding is ssid_len:u8, ssid:ssid_len bytes, rssi:i8, channel:u8,
 * auth:u8, bssid:6 bytes, channel_width:u8, center_freq:u16 little endian.
 *
 * @param index Index of the AP, below the count of the list.
 * @param buf   Out: the encoded AP.
 * @param size  Size of buf, at least WIFI_SCAN_RESULT_MAX_BYTES.
 * @param len   Out: the number of bytes written.
 *
 * @return 0, -EAGAIN if the list is not done, -ERANGE if index is out of
 *         range, or -EINVAL if buf is too small.
 */
int32_t wifi_scan_list_encode(const wifi_scan_list_t *list, size_t index, uint8_t *buf, size_t size,
                              size_t *len);

/**
 * @brief Create the lock and set the list to idle. Called once from
 * wifi_init().
 *
 * @return 0, or -1 if the lock could not be created.
 */
int32_t wifi_scan_init(void);

/**
 * @brief Start a scan of all channels. Body of wifi_start_scan().
 *
 * @return 0, -EBUSY if a scan is running, or -EAGAIN if the SDK rejected the
 *         start, for example during the scan of a join.
 */
int32_t wifi_scan_start(void);

/**
 * @brief Keep the channel that the AP with this BSSID announces, for
 * wifi_scan_collect(): the scan items of the SDK only have the primary
 * channel. Called in an SDK task for each beacon and probe response, see
 * wifi_scan_hook.c. Emptied by wifi_scan_start(). Keeps the WIFI_SCAN_MAX_APS
 * strongest APs.
 */
void wifi_scan_store_channel(const uint8_t bssid[WIFI_SCAN_BSSID_LEN], int8_t rssi,
                             wifi_channel_t channel);

/**
 * @brief Collect the APs of a finished scan and set the list to done.
 *
 * Called in the WiFi event task after the SDK reported CODE_WIFI_ON_SCAN_DONE.
 * Ignored when no scan is running.
 */
void wifi_scan_collect(void);

/**
 * @brief The state of the list, a wifi_scan_state_t. Body of
 * wifi_get_scan_state().
 */
int32_t wifi_scan_get_state(uint8_t *state);

/**
 * @brief The number of APs found, 0 unless the scan is done. Body of
 * wifi_get_scan_count().
 */
int32_t wifi_scan_get_count(uint8_t *count);

/**
 * @brief One encoded AP of a done list, see wifi_scan_list_encode(). Body of
 * wifi_get_scan_result().
 */
int32_t wifi_scan_get_result(size_t index, uint8_t *buf, size_t size, size_t *len);

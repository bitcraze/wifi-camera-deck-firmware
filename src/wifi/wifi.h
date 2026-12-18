#pragma once

/* The WiFi link of the deck, the bitcraze.wifi contract: a station that
 * joins a network, or an access point (AP) that other devices join. The
 * address of the deck on the network belongs to the network module, which
 * the link brings up and down. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct netif;

/* The values of the path wifi.state. */
typedef enum {
    WIFI_CONN_STATE_IDLE = 0,
    WIFI_CONN_STATE_CONNECTING = 1,
    WIFI_CONN_STATE_CONNECTED = 2,
    WIFI_CONN_STATE_FAILED = 3,
} wifi_conn_state_t;

/* The values of the path wifi.mode. */
typedef enum {
    WIFI_MODE_STATION = 0,
    WIFI_MODE_AP = 1,
} wifi_mode_t;

#define WIFI_MODE_COUNT 2u
#define WIFI_MAC_LEN 6u

/* Creates the WiFi event task, the locks, the TCP/IP stack and the WiFi
 * firmware task. 0 on success. */
int32_t wifi_init(void);
/* Stores the SSID, 0 to 32 bytes. -EINVAL otherwise. */
int32_t wifi_set_ssid(const uint8_t *ssid, size_t len);
/* The stored SSID. size is at least 32. */
int32_t wifi_get_ssid(uint8_t *ssid, size_t size, size_t *len);
/* Stores the passphrase, not NUL-terminated: len 0 for an open network, or
 * 8 to 63 printable ASCII characters. -EINVAL otherwise. It is kept in RAM
 * only and never read back. */
int32_t wifi_set_password(const char *password, size_t len);
/* Stores the mode, a wifi_mode_t. -EINVAL otherwise. */
int32_t wifi_set_mode(uint8_t mode);
int32_t wifi_get_mode(uint8_t *mode);
/* Stores the AP channel, 1 to 13. -EINVAL otherwise. */
int32_t wifi_set_ap_channel(uint8_t channel);
int32_t wifi_get_ap_channel(uint8_t *channel);
/* Stores the country code, two uppercase letters of the list in
 * wifi_country.h, not NUL-terminated. -EINVAL otherwise. Applied by
 * wifi_connect(), and by wifi_start_scan() while the link is idle. */
int32_t wifi_set_country(const char *code, size_t len);
/* The stored country code, 2 bytes, not NUL-terminated. */
int32_t wifi_get_country(char code[2]);
/* Starts the link with the stored settings of wifi and network, stopping the
 * current one. A station keeps rejoining after a loss. Returns once the start
 * has begun; the progress is notified on wifi.state and wifi.fail_reason.
 * -ENOENT if no SSID is set and -EINVAL if the settings cannot be applied,
 * with *why set; -EAGAIN if the WiFi is not started yet, -EIO if the SDK
 * refused the join. */
int32_t wifi_connect(const char **why);
/* Stops the link and the network. */
int32_t wifi_disconnect(void);
int32_t wifi_get_state(wifi_conn_state_t *state);
/* A wifi_conn_fail_reason_t value from wifi_conn.h. */
int32_t wifi_get_fail_reason(uint8_t *reason);
/* Starts a scan for APs, on the channels of the stored country while the
 * link is idle, else of the country of the link. -EBUSY if a scan is running,
 * -EAGAIN if the WiFi could not start it now, for example during the scan of
 * a join, -EPERM while the deck runs an AP, -EIO if the SDK refused the
 * country. The scan state is notified on the path
 * wifi.scan_state. */
int32_t wifi_start_scan(void);
/* A wifi_scan_state_t value from wifi_scan.h. */
int32_t wifi_get_scan_state(uint8_t *state);
/* The number of APs found by the last scan, 0 unless the scan is done. */
int32_t wifi_get_scan_count(uint8_t *count);
/* One AP of the last scan, encoded as described in wifi_scan.h.
 * -EAGAIN if no scan is done, -ERANGE if index is not below the count. */
int32_t wifi_get_scan_result(size_t index, uint8_t *buf, size_t size, size_t *len);
/* The signal strength of the last beacon from the access point, in dBm.
 * Non-zero return if it is not known: not a connected station. */
int32_t wifi_get_rssi(int *rssi);
/* The channel in use, 0 when not connected. For a 40 MHz channel, its primary
 * 20 MHz channel. */
int32_t wifi_get_channel(uint8_t *channel);
/* The width, 20 or 40, and the centre frequency of the whole channel in use,
 * in MHz. 0 when not connected. Both may be NULL. */
int32_t wifi_get_channel_width(uint8_t *width_mhz, uint16_t *center_mhz);
/* Station: the BSSID of the AP joined. AP: its own. Zeros when not
 * connected. */
int32_t wifi_get_bssid(uint8_t bssid[WIFI_MAC_LEN]);
/* The MAC address of the station interface. */
int32_t wifi_get_mac(uint8_t mac[WIFI_MAC_LEN]);
/* AP: the number of stations joined. 0 in station mode. */
int32_t wifi_get_ap_clients(uint8_t *count);

/* SDK callout, called by the WiFi firmware on network events.*/
void wifi_event_handler(uint32_t code);

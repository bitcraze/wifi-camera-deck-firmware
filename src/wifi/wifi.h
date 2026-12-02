#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct netif;

/* The values of the path wifi.state. */
typedef enum {
    WIFI_CONN_STATE_DISCONNECTED = 0,
    WIFI_CONN_STATE_CONNECTING = 1,
    WIFI_CONN_STATE_CONNECTED = 2,
    WIFI_CONN_STATE_GOT_IP = 3,
    WIFI_CONN_STATE_FAILED = 4,
} wifi_conn_state_t;

/* Creates the WiFi event task, the locks, the TCP/IP stack and the WiFi
 * firmware task. 0 on success. */
int32_t wifi_init(void);
bool wifi_get_connected(void);
bool wifi_get_network_ready(void);
/* Stores the SSID of the network to join, 1 to 32 bytes. -EINVAL otherwise. */
int32_t wifi_set_ssid(const uint8_t *ssid, size_t len);
/* The stored SSID, empty until set. size is at least 32. */
int32_t wifi_get_ssid(uint8_t *ssid, size_t size, size_t *len);
/* Stores the passphrase, not NUL-terminated: len 0 for an open network, or
 * 8 to 63. -EINVAL otherwise. It is kept in RAM only and never read back. */
int32_t wifi_set_password(const char *password, size_t len);
/* Joins the stored network, leaving the current one, and keeps rejoining
 * after a loss. Returns once the join has started; the progress is notified
 * on wifi.state and wifi.fail_reason. -ENOENT if no SSID is set, -EAGAIN if
 * the WiFi is not started yet, -EIO if the SDK refused the join. */
int32_t wifi_connect(void);
/* Leaves the network and stops rejoining. */
int32_t wifi_disconnect(void);
int32_t wifi_get_state(wifi_conn_state_t *state);
/* A wifi_conn_fail_reason_t value from wifi_conn.h. */
int32_t wifi_get_fail_reason(uint8_t *reason);
/* The IPv4 address, netmask, gateway and DNS server, 4 bytes each in network
 * byte order. All 0 without an address. */
int32_t wifi_get_ip_info(uint8_t ip[4], uint8_t netmask[4], uint8_t gateway[4], uint8_t dns[4]);
/* Starts a scan for APs. -EBUSY if a scan is running, -EAGAIN if the WiFi
 * could not start it now, for example during the scan of a join. The scan
 * state is notified on the path wifi.scan_state. */
int32_t wifi_start_scan(void);
/* A wifi_scan_state_t value from wifi_scan.h. */
int32_t wifi_get_scan_state(uint8_t *state);
/* The number of APs found by the last scan, 0 unless the scan is done. */
int32_t wifi_get_scan_count(uint8_t *count);
/* One AP of the last scan, encoded as described in wifi_scan.h.
 * -EAGAIN if no scan is done, -ERANGE if index is not below the count. */
int32_t wifi_get_scan_result(size_t index, uint8_t *buf, size_t size, size_t *len);
/* The station interface, NULL until the WiFi firmware has created it */
struct netif *wifi_get_netif(void);
/* The signal strength of the last beacon from the access point, in dBm.
 * Non-zero return if it is not known. */
int32_t wifi_get_rssi(int *rssi);

/* SDK callout, called by the WiFi firmware on network events.*/
void wifi_event_handler(uint32_t code);

#pragma once

/* The network to join, the connection state and the reason of a failed
 * join, free of SDK dependencies so that it can be host tested. Internal
 * header of the wifi module: the caller guards the connection with a lock. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIFI_CONN_SSID_MAX_LEN 32
#define WIFI_CONN_PASSWORD_MIN_LEN 8
#define WIFI_CONN_PASSWORD_MAX_LEN 63

/* A join that is connected but has no IP address after this long is
 * reported as failed, with the reason no IP address. */
#define WIFI_CONN_DHCP_TIMEOUT_MS 15000u

/* The values of the path wifi.state. */
typedef enum {
    WIFI_CONN_STATE_DISCONNECTED = 0,
    WIFI_CONN_STATE_CONNECTING = 1,
    WIFI_CONN_STATE_CONNECTED = 2,
    WIFI_CONN_STATE_GOT_IP = 3,
    WIFI_CONN_STATE_FAILED = 4,
} wifi_conn_state_t;

/* The values of the path wifi.fail_reason. */
typedef enum {
    WIFI_CONN_FAIL_NONE = 0,
    WIFI_CONN_FAIL_AP_NOT_FOUND = 1,
    WIFI_CONN_FAIL_AUTH = 2,
    WIFI_CONN_FAIL_NO_IP = 3,
    WIFI_CONN_FAIL_OTHER = 4,
} wifi_conn_fail_reason_t;

/* The status codes of the SDK that the module tells apart, WLAN_FW_* in
 * qcc74x_macsw/include/export/qcc74x_fw_api.h. */
#define WIFI_CONN_CODE_AUTHENTICATION_FAILURE 2u
#define WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_CONNECTION 7u
#define WIFI_CONN_CODE_4WAY_HANDSHAKE_PSK_TIMEOUT 8u
#define WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL 12u
#define WIFI_CONN_CODE_NETWORK_SECURITY_NOMATCH 17u
#define WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH 19u
#define WIFI_CONN_CODE_DISCONNECT_BY_USER_NO_DEAUTH 20u

/* What an event changed: a mask of these, for the paths to notify. */
#define WIFI_CONN_CHANGED_STATE 0x01u
#define WIFI_CONN_CHANGED_FAIL_REASON 0x02u

typedef struct {
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];
    uint8_t ssid_len;  // 0 until set
    char password[WIFI_CONN_PASSWORD_MAX_LEN + 1];  // NUL-terminated
    uint8_t password_len;
    uint8_t state;        // a wifi_conn_state_t
    uint8_t fail_reason;  // a wifi_conn_fail_reason_t
    bool active;          // a join was asked for and not stopped
    bool joined;          // the running attempt got CONNECTED
    uint32_t connected_ms;  // when the running attempt got CONNECTED
} wifi_conn_t;

/**
 * @brief Set the connection to disconnected, without a network.
 */
void wifi_conn_init(wifi_conn_t *conn);

/**
 * @brief Store the SSID of the network to join, as bytes.
 *
 * @return 0, or -EINVAL if ssid_len is 0 or above WIFI_CONN_SSID_MAX_LEN.
 */
int32_t wifi_conn_set_ssid(wifi_conn_t *conn, const uint8_t *ssid, size_t ssid_len);

/**
 * @brief Store the passphrase of the network to join.
 *
 * @param password    The passphrase, not NUL-terminated. Not used if len is 0.
 * @param password_len 0 for an open network, or WIFI_CONN_PASSWORD_MIN_LEN to
 *                    WIFI_CONN_PASSWORD_MAX_LEN.
 *
 * @return 0, or -EINVAL for any other length, or a NUL in the passphrase.
 */
int32_t wifi_conn_set_password(wifi_conn_t *conn, const char *password, size_t password_len);

/**
 * @brief Start a join of the stored network.
 *
 * Sets the state to connecting and the fail reason to none.
 *
 * @return WIFI_CONN_CHANGED_* mask, or -ENOENT if no SSID is set.
 */
int32_t wifi_conn_begin(wifi_conn_t *conn);

/**
 * @brief Stop joining, or leave the network. Sets the state to disconnected.
 *
 * @return WIFI_CONN_CHANGED_* mask.
 */
uint8_t wifi_conn_end(wifi_conn_t *conn);

/* The SDK events. Each returns a WIFI_CONN_CHANGED_* mask. Events while no
 * join is active only bring the state to disconnected. */

uint8_t wifi_conn_on_connecting(wifi_conn_t *conn);

/**
 * @param now_ms The current time in milliseconds, may wrap. Starts the
 *               DHCP timeout.
 */
uint8_t wifi_conn_on_connected(wifi_conn_t *conn, uint32_t now_ms);

uint8_t wifi_conn_on_got_ip(wifi_conn_t *conn);

/**
 * @brief The IP address was lost while still connected. Back to connected,
 * and the DHCP timeout starts again.
 */
uint8_t wifi_conn_on_lost_ip(wifi_conn_t *conn, uint32_t now_ms);

/**
 * @brief The join failed, or the network was left.
 *
 * A disconnect that the deck asked for (status codes 19 and 20) is not a
 * failure: it leaves the state as it is, since a new join may already be
 * running. Any other code sets the fail reason and the state to failed.
 *
 * @param status_code The SDK status code of the disconnect.
 */
uint8_t wifi_conn_on_disconnect(wifi_conn_t *conn, uint16_t status_code);

/**
 * @brief Report a join that has been connected without an IP address for
 * WIFI_CONN_DHCP_TIMEOUT_MS as failed, with the reason no IP address.
 */
uint8_t wifi_conn_check_dhcp_timeout(wifi_conn_t *conn, uint32_t now_ms);

/**
 * @brief The fail reason of a disconnect with this SDK status code.
 *
 * @param joined Whether the attempt got CONNECTED before the disconnect.
 */
wifi_conn_fail_reason_t wifi_conn_fail_reason_of(uint16_t status_code, bool joined);

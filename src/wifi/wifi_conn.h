#pragma once

/* WiFi connection: stores the network to join, joins and leaves it in the
 * SDK, tracks the connection state and the reason of a failed join, and
 * serves them to the public wrappers in wifi.c. Internal header of the wifi
 * module.
 *
 * The functions that take a wifi_conn_t handle the connection struct itself,
 * and leave the locking to the caller. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wifi.h" /* wifi_conn_state_t */

#define WIFI_CONN_SSID_MAX_LEN 32
#define WIFI_CONN_PASSWORD_MIN_LEN 8
#define WIFI_CONN_PASSWORD_MAX_LEN 63

/* A join that is connected but has no IP address after this long is
 * reported as failed, with the reason no IP address. */
#define WIFI_CONN_DHCP_TIMEOUT_MS 15000u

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
    bool active;          // a join was asked for and not stopped; auto-reconnect is assumed on while set
    bool joined;          // the running attempt got CONNECTED
    uint32_t connected_ms;  // when the running attempt got CONNECTED
} wifi_conn_t;

/**
 * @brief Set the connection to disconnected, without a network.
 */
void wifi_conn_reset(wifi_conn_t *conn);

/**
 * @brief Store the SSID of the network to join, as bytes.
 *
 * @return 0, or -EINVAL if ssid_len is 0 or above WIFI_CONN_SSID_MAX_LEN.
 */
int32_t wifi_conn_store_ssid(wifi_conn_t *conn, const uint8_t *ssid, size_t ssid_len);

/**
 * @brief Store the passphrase of the network to join.
 *
 * @param password    The passphrase, not NUL-terminated. Not used if len is 0.
 * @param password_len 0 for an open network, or WIFI_CONN_PASSWORD_MIN_LEN to
 *                    WIFI_CONN_PASSWORD_MAX_LEN.
 *
 * @return 0, or -EINVAL for any other length, or a NUL in the passphrase.
 */
int32_t wifi_conn_store_password(wifi_conn_t *conn, const char *password, size_t password_len);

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

/**
 * @brief The SDK status code of a disconnect in plain text, for the console.
 */
const char *wifi_conn_status_text(uint16_t status_code);

/**
 * @brief Called in the timer task when the DHCP timeout runs out. It must not
 * block: it hands the timeout to the WiFi event task, which then calls
 * wifi_conn_handle_dhcp_timeout().
 */
typedef void (*wifi_conn_dhcp_timeout_fn_t)(void);

/**
 * @brief Create the locks and the DHCP timer, and set the connection to
 * disconnected, without a network. Called once from wifi_init().
 *
 * @param on_dhcp_timeout Called when the DHCP timeout runs out.
 * @return 0, or -1 if a lock or the timer could not be created.
 */
int32_t wifi_conn_init(wifi_conn_dhcp_timeout_fn_t on_dhcp_timeout);

/**
 * @brief Allow joins, once the SDK reported CODE_WIFI_ON_MGMR_DONE.
 */
void wifi_conn_set_ready(void);

/**
 * @brief Store the SSID of the network to join, see wifi_conn_store_ssid().
 * Body of wifi_set_ssid().
 */
int32_t wifi_conn_set_ssid(const uint8_t *ssid, size_t len);

/**
 * @brief The stored SSID, empty until set. Body of wifi_get_ssid().
 *
 * @return 0, or -EINVAL if size is below WIFI_CONN_SSID_MAX_LEN.
 */
int32_t wifi_conn_get_ssid(uint8_t *ssid, size_t size, size_t *len);

/**
 * @brief Store the passphrase, see wifi_conn_store_password(). Body of
 * wifi_set_password().
 */
int32_t wifi_conn_set_password(const char *password, size_t len);

/**
 * @brief Join the stored network, leaving the current one, and keep
 * rejoining after a loss. Body of wifi_connect().
 *
 * @return 0, -ENOENT if no SSID is set, -EAGAIN before wifi_conn_set_ready(),
 *         or -EIO if the SDK refused the join.
 */
int32_t wifi_conn_connect(void);

/**
 * @brief Leave the network and stop rejoining. Body of wifi_disconnect().
 *
 * @return 0, or -EIO if the SDK refused to stop rejoining.
 */
int32_t wifi_conn_disconnect(void);

/**
 * @brief The state, a wifi_conn_state_t. Body of wifi_get_state().
 */
int32_t wifi_conn_get_state(uint8_t *state);

/**
 * @brief The fail reason, a wifi_conn_fail_reason_t. Body of
 * wifi_get_fail_reason().
 */
int32_t wifi_conn_get_fail_reason(uint8_t *reason);

/**
 * @brief Update the connection on an SDK event, and start or stop the DHCP
 * timeout.
 *
 * Called in the WiFi event task, queued by wifi_event_handler(). Codes other than
 * CODE_WIFI_ON_CONNECTING, _CONNECTED, _GOT_IP, _LOST_IP and _DISCONNECT
 * change nothing.
 *
 * @param status_code The SDK status code of a disconnect, else 0.
 */
void wifi_conn_handle_event(uint32_t code, uint16_t status_code);

/**
 * @brief Fail a join that has been connected without an IP address for
 * WIFI_CONN_DHCP_TIMEOUT_MS, see wifi_conn_check_dhcp_timeout().
 *
 * Called in the WiFi event task, after the on_dhcp_timeout of
 * wifi_conn_init().
 */
void wifi_conn_handle_dhcp_timeout(void);

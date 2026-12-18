#pragma once

/* WiFi link: stores the settings of the link, starts and stops it in the SDK
 * as a station or as an access point (AP), tracks the link state, the reason
 * of a failure and the stations joined to the AP, and serves them to the
 * public wrappers in wifi.c. Brings the network module up and down with the
 * link. Internal header of the wifi module.
 *
 * The functions that take a wifi_conn_t handle the connection struct itself,
 * and leave the locking to the caller. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wifi.h" /* wifi_conn_state_t, wifi_mode_t */
#include "wifi_country.h"

#define WIFI_CONN_SSID_MAX_LEN 32
#define WIFI_CONN_PASSWORD_MIN_LEN 8
#define WIFI_CONN_PASSWORD_MAX_LEN 63
#define WIFI_CONN_AP_CHANNEL_MIN 1u
#define WIFI_CONN_AP_CHANNEL_MAX 13u
#define WIFI_CONN_AP_CHANNEL_DEFAULT 6u

/* The values of the path wifi.fail_reason. */
typedef enum {
    WIFI_CONN_FAIL_NONE = 0,
    WIFI_CONN_FAIL_NOT_FOUND = 1,
    WIFI_CONN_FAIL_AUTH = 2,
    WIFI_CONN_FAIL_AP_START = 3,
    WIFI_CONN_FAIL_OTHER = 4,
    WIFI_CONN_FAIL_LOST = 5,
} wifi_conn_fail_reason_t;

/* The status codes of the SDK that the module tells apart, WLAN_FW_* in
 * qcc74x_macsw/include/export/qcc74x_fw_api.h. */
#define WIFI_CONN_CODE_AUTHENTICATION_FAILURE 2u
#define WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_NOT_CONNECTION 6u
#define WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_CONNECTION 7u
#define WIFI_CONN_CODE_4WAY_HANDSHAKE_PSK_TIMEOUT 8u
#define WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL 12u
#define WIFI_CONN_CODE_NETWORK_SECURITY_NOMATCH 17u
/* A leave by the WiFi stack while joined: asked for by the deck, or not. */
#define WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH 19u
#define WIFI_CONN_CODE_DISCONNECT_BY_USER_NO_DEAUTH 20u

/* How long after the disconnect by the AP its answer to a WPA3 password is
 * waited for, in milliseconds: about 1 ms was seen. */
#define WIFI_CONN_REJECTED_WAIT_MS 50u

/* Station keep-alive period, in seconds */
#define WIFI_CONN_KEEPALIVE_S 5u

/* The watch for a silent AP, see wifi_conn_on_ap_silence(). In milliseconds. */
#define WIFI_CONN_CHECK_PERIOD_MS 500u /* between two checks */
#define WIFI_CONN_PROBE_MS 2000u       /* silent for this long: ask for an answer */
#define WIFI_CONN_LOST_MS 3000u        /* silent for this long: the network is lost */
#define WIFI_CONN_HEARD_MS 1000u       /* lost, and silent for less than this: heard again */
#define WIFI_CONN_RECOVERED_MS 2000u   /* heard again for this long: the network is back */

/* What an event changed: a mask of these, for the paths to notify. */
#define WIFI_CONN_CHANGED_STATE 0x01u
#define WIFI_CONN_CHANGED_FAIL_REASON 0x02u
#define WIFI_CONN_CHANGED_AP_CLIENTS 0x04u

typedef struct {
    /* The settings, applied by wifi_conn_begin() */
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];
    uint8_t ssid_len;
    char password[WIFI_CONN_PASSWORD_MAX_LEN + 1];  // NUL-terminated
    uint8_t password_len;
    uint8_t mode;        // a wifi_mode_t
    uint8_t ap_channel;  // 1 to 13
    char country[WIFI_COUNTRY_CODE_LEN + 1];  // a code of wifi_country.h, NUL-terminated
    /* The link */
    uint8_t running_mode;     // the mode applied by wifi_conn_begin()
    uint8_t running_channel;  // AP: the channel applied by wifi_conn_begin()
    uint8_t state;            // a wifi_conn_state_t
    uint8_t fail_reason;      // a wifi_conn_fail_reason_t
    uint8_t ap_clients;       // AP: stations joined
    uint8_t ap_stops_requested;  // AP stops asked for, whose event is not in yet
    bool sta_leave_requested;    // station left by the deck, its disconnect not in yet
    bool active;              // a link was asked for and not stopped
    bool joined;              // station: the running attempt got CONNECTED
    /* The watch for a silent AP, while joined */
    bool watched;             // checked since the join, watched_since_ms is set
    bool silent;              // the AP went silent: lost, until it is back
    bool heard;               // silent, but heard again since heard_since_ms
    uint32_t watched_since_ms;
    uint32_t heard_since_ms;
} wifi_conn_t;

/**
 * @brief Set the settings to their defaults and the link to idle.
 */
void wifi_conn_reset(wifi_conn_t *conn);

/**
 * @brief Store the SSID, as bytes.
 *
 * @return 0, or -EINVAL if ssid_len is above WIFI_CONN_SSID_MAX_LEN.
 */
int32_t wifi_conn_store_ssid(wifi_conn_t *conn, const uint8_t *ssid, size_t ssid_len);

/**
 * @brief Store the passphrase.
 *
 * @param password    The passphrase, not NUL-terminated. Not used if len is 0.
 * @param password_len 0 for an open network, or WIFI_CONN_PASSWORD_MIN_LEN to
 *                    WIFI_CONN_PASSWORD_MAX_LEN.
 *
 * @return 0, or -EINVAL for any other length, or a character outside
 *         printable ASCII (0x20 to 0x7e) in the passphrase.
 */
int32_t wifi_conn_store_password(wifi_conn_t *conn, const char *password, size_t password_len);

/**
 * @brief Store the mode, a wifi_mode_t.
 *
 * @return 0, or -EINVAL for an unknown mode.
 */
int32_t wifi_conn_store_mode(wifi_conn_t *conn, uint8_t mode);

/**
 * @brief Store the AP channel.
 *
 * @return 0, or -EINVAL outside WIFI_CONN_AP_CHANNEL_MIN to _MAX.
 */
int32_t wifi_conn_store_ap_channel(wifi_conn_t *conn, uint8_t channel);

/**
 * @brief Store the country code.
 *
 * @param code A code of wifi_country.h, not NUL-terminated.
 *
 * @return 0, or -EINVAL for a code that is not in the list.
 */
int32_t wifi_conn_store_country(wifi_conn_t *conn, const char *code, size_t len);

/**
 * @brief Check the settings before a start.
 *
 * @param why Out: on failure, why, for the client.
 *
 * @return 0, -ENOENT if no SSID is set, or -EINVAL if the settings cannot be
 *         applied: an AP channel that the country does not allow, or an AP
 *         SSID with a NUL byte.
 */
int32_t wifi_conn_check(const wifi_conn_t *conn, const char **why);

/**
 * @brief Start the link with the stored settings.
 *
 * Applies the mode and the channel, sets the state to connecting and the fail
 * reason to none, and clears the AP stations.
 *
 * @return WIFI_CONN_CHANGED_* mask, or -ENOENT if no SSID is set.
 */
int32_t wifi_conn_begin(wifi_conn_t *conn);

/**
 * @brief Stop the link. Sets the state to idle.
 *
 * @return WIFI_CONN_CHANGED_* mask.
 */
uint8_t wifi_conn_end(wifi_conn_t *conn);

/* The SDK events. Each returns a WIFI_CONN_CHANGED_* mask. Events while no
 * link is active only bring the state to idle. Station events are ignored in
 * AP mode, and AP events in station mode. */

uint8_t wifi_conn_on_connecting(wifi_conn_t *conn);

uint8_t wifi_conn_on_connected(wifi_conn_t *conn);

/**
 * @brief The join failed, or the network was left.
 *
 * The first disconnect after wifi_conn_expect_sta_leave() is that leave, with
 * any status code, and not a failure: it leaves the state as it is, since a
 * new join may already be running. Any other disconnect sets the fail reason
 * and the state to failed, including the codes 19 and 20: the WiFi stack
 * also leaves on its own with them, for example when the AP does not answer
 * the SA Query of protected management frames.
 *
 * @param status_code The SDK status code of the disconnect.
 */
uint8_t wifi_conn_on_disconnect(wifi_conn_t *conn, uint16_t status_code);

/**
 * @brief A check of the AP joined, every WIFI_CONN_CHECK_PERIOD_MS.
 *
 * The SDK reports a lost AP only after about 10 s without beacons. This
 * reports it after WIFI_CONN_LOST_MS without any frame: the state goes to
 * failed, with the reason lost. The SDK keeps the link meanwhile: the state
 * goes back to connected if the AP is heard again for WIFI_CONN_RECOVERED_MS
 * before the SDK gives up. Ignored while no network is joined.
 *
 * @param silent_ms Time since the last frame from the AP. The time before the
 *                  join does not count.
 * @param now_ms    The current time in milliseconds, may wrap.
 * @param probe     Out: whether to send the AP a frame. An AP that is there
 *                  acknowledges it, and one that restarted meanwhile, and
 *                  forgot the deck, refuses it.
 */
uint8_t wifi_conn_on_ap_silence(wifi_conn_t *conn, uint32_t silent_ms, uint32_t now_ms, bool *probe);

/**
 * @brief The deck leaves the station link: the next disconnect is not a
 * failure. Until the next join starts, at CONNECTING, or is done, at
 * CONNECTED: a leave that gives no disconnect is then forgotten. A leave
 * gives none when the SDK is between two of its own joins, and the SDK did
 * not post CONNECTING in tests on hardware.
 */
void wifi_conn_expect_sta_leave(wifi_conn_t *conn);

/**
 * @brief The AP was asked to stop: its stop event is not a failure. Pending
 * stops are forgotten when a station link begins.
 */
void wifi_conn_expect_ap_stop(wifi_conn_t *conn);

/**
 * @brief The AP stop asked for failed: no stop event will come.
 */
void wifi_conn_cancel_ap_stop(wifi_conn_t *conn);

uint8_t wifi_conn_on_ap_started(wifi_conn_t *conn);

/**
 * @brief The AP stopped. A stop that the deck asked for is not a failure.
 * Any other stop sets the state to failed: with the reason AP start before the
 * AP was up, other after.
 */
uint8_t wifi_conn_on_ap_stopped(wifi_conn_t *conn);

/**
 * @brief The SDK refused to start the AP.
 */
uint8_t wifi_conn_on_ap_start_failed(wifi_conn_t *conn);

uint8_t wifi_conn_on_ap_station_joined(wifi_conn_t *conn);

uint8_t wifi_conn_on_ap_station_left(wifi_conn_t *conn);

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
 * @brief Create the locks and set the link to idle, with the default
 * settings. Called once from wifi_init().
 *
 * @return 0, or -1 if a lock could not be created.
 */
int32_t wifi_conn_init(void);

/**
 * @brief Allow starts, once the SDK reported CODE_WIFI_ON_MGMR_DONE.
 */
void wifi_conn_set_ready(void);

/* Bodies of the setters and getters of wifi.c, see wifi_conn_store_*(). */
int32_t wifi_conn_set_ssid(const uint8_t *ssid, size_t len);
/* size is at least WIFI_CONN_SSID_MAX_LEN, else -EINVAL. */
int32_t wifi_conn_get_ssid(uint8_t *ssid, size_t size, size_t *len);
int32_t wifi_conn_set_password(const char *password, size_t len);
int32_t wifi_conn_set_mode(uint8_t mode);
int32_t wifi_conn_get_mode(uint8_t *mode);
int32_t wifi_conn_set_ap_channel(uint8_t channel);
int32_t wifi_conn_get_ap_channel(uint8_t *channel);
int32_t wifi_conn_set_country(const char *code, size_t len);
/* code holds WIFI_COUNTRY_CODE_LEN bytes, not NUL-terminated. */
int32_t wifi_conn_get_country(char code[WIFI_COUNTRY_CODE_LEN]);

/**
 * @brief Start the link with the stored settings, stopping the current one,
 * and bring the network up with it. Applies the stored country to the SDK
 * between the stop and the start. Body of wifi_connect().
 *
 * @param why Out: on -ENOENT or -EINVAL, why, for the client.
 *
 * @return 0, -ENOENT if no SSID is set, -EINVAL if the wifi or network
 *         settings cannot be applied, -EAGAIN before wifi_conn_set_ready(),
 *         or -EIO if the SDK refused the join.
 */
int32_t wifi_conn_connect(const char **why);

/**
 * @brief Before a scan: apply the stored country to the SDK if the link is
 * idle, so that the scan covers its channels. While a link is active, the
 * scan keeps the country that wifi_conn_connect() applied.
 *
 * @return 0, or -EIO if the SDK refused the country.
 */
int32_t wifi_conn_prepare_scan(void);

/**
 * @brief Stop the link and the network. Body of wifi_disconnect().
 *
 * @return 0, or -EIO if the SDK refused to stop rejoining.
 */
int32_t wifi_conn_disconnect(void);

/* Bodies of the getters of wifi.c */
int32_t wifi_conn_get_state(uint8_t *state);
int32_t wifi_conn_get_fail_reason(uint8_t *reason);
int32_t wifi_conn_get_ap_clients(uint8_t *count);

/**
 * @brief The mode and AP channel of the link, and whether it is connected.
 */
int32_t wifi_conn_get_link(uint8_t *mode, uint8_t *channel, bool *connected);

/**
 * @brief Whether the deck runs an AP: from a start in AP mode until the stop.
 */
bool wifi_conn_get_ap_active(void);

/**
 * @brief Update the link on an SDK event, and bring the network up or down
 * with it.
 *
 * Called in the WiFi event task, queued by wifi_event_handler(). Codes other
 * than CODE_WIFI_ON_CONNECTING, _CONNECTED, _DISCONNECT, _AP_STARTED,
 * _AP_STOPPED, _AP_STA_ADD and _AP_STA_DEL change nothing.
 *
 * @param status_code The SDK status code of a disconnect, else 0.
 */
void wifi_conn_handle_event(uint32_t code, uint16_t status_code);

/**
 * @brief The AP answered that the WPA3 password is wrong: the disconnect that
 * goes with it is a failed authentication, also with the status code
 * WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_NOT_CONNECTION, which a disconnect for
 * another reason gives too.
 *
 * Called in an SDK task, shortly before or after the disconnect, see
 * wifi_auth_hook.c.
 */
void wifi_conn_password_rejected(void);

/**
 * @brief Check whether the AP joined is still heard, and update the link and
 * the network if not, or if it is back, see wifi_conn_on_ap_silence(). Does
 * nothing while no network is joined.
 *
 * Called in the WiFi event task every WIFI_CONN_CHECK_PERIOD_MS.
 */
void wifi_conn_check_ap(void);

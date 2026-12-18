#include "wifi_conn.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "wifi_mgmr_ext.h"
#include "fhost_wpa.h"

#include "apiservice.h"
#include "consoleservice.h"
#include "network.h"
#include "wifi_internal.h"

#define WIFI_CONN_AKM_WPA2 "WPA2"

/* The WiFi manager is initialized and can start a link. */
static volatile bool s_ready;

/* Guards the SDK calls that start and stop the link, so that they are not
 * interleaved. */
static SemaphoreHandle_t s_network_lock;
static StaticSemaphore_t s_network_lock_storage;

/* Guards s_conn. */
static SemaphoreHandle_t s_conn_lock;
static StaticSemaphore_t s_conn_lock_storage;
static wifi_conn_t       s_conn;

/* The AP answered that the WPA3 password is wrong, in the running join. */
static volatile bool s_password_rejected;

static uint8_t set_state(wifi_conn_t *conn, uint8_t state)
{
    if (conn->state == state) {
        return 0;
    }
    conn->state = state;
    return WIFI_CONN_CHANGED_STATE;
}

static uint8_t set_fail_reason(wifi_conn_t *conn, uint8_t reason)
{
    if (conn->fail_reason == reason) {
        return 0;
    }
    conn->fail_reason = reason;
    return WIFI_CONN_CHANGED_FAIL_REASON;
}

static uint8_t set_ap_clients(wifi_conn_t *conn, uint8_t count)
{
    if (conn->ap_clients == count) {
        return 0;
    }
    conn->ap_clients = count;
    return WIFI_CONN_CHANGED_AP_CLIENTS;
}

/* Set the fail reason before the state, so that a client that sees failed
 * reads the reason of this failure. */
static uint8_t fail(wifi_conn_t *conn, uint8_t reason)
{
    return set_fail_reason(conn, reason) | set_state(conn, WIFI_CONN_STATE_FAILED);
}

/* Each join starts a new watch for a silent AP. */
static void set_joined(wifi_conn_t *conn, bool joined)
{
    conn->joined = joined;
    conn->watched = false;
    conn->silent = false;
    conn->heard = false;
}

void wifi_conn_reset(wifi_conn_t *conn)
{
    memset(conn, 0, sizeof(*conn));
    conn->mode = WIFI_MODE_STATION;
    conn->ap_channel = WIFI_CONN_AP_CHANNEL_DEFAULT;
    memcpy(conn->country, WIFI_COUNTRY_DEFAULT, sizeof(conn->country));
    conn->running_mode = WIFI_MODE_STATION;
    conn->state = WIFI_CONN_STATE_IDLE;
    conn->fail_reason = WIFI_CONN_FAIL_NONE;
}

int32_t wifi_conn_store_ssid(wifi_conn_t *conn, const uint8_t *ssid, size_t ssid_len)
{
    if (ssid_len > WIFI_CONN_SSID_MAX_LEN || (ssid == NULL && ssid_len > 0)) {
        return -EINVAL;
    }
    memset(conn->ssid, 0, sizeof(conn->ssid));
    if (ssid_len > 0) {
        memcpy(conn->ssid, ssid, ssid_len);
    }
    conn->ssid_len = (uint8_t)ssid_len;
    return 0;
}

/* A WPA passphrase is printable ASCII, 0x20 to 0x7e. */
static bool password_is_printable_ascii(const char *password, size_t password_len)
{
    for (size_t i = 0; i < password_len; i++) {
        const unsigned char c = (unsigned char)password[i];
        if (c < 0x20u || c > 0x7eu) {
            return false;
        }
    }
    return true;
}

int32_t wifi_conn_store_password(wifi_conn_t *conn, const char *password, size_t password_len)
{
    if (password_len != 0 &&
        (password == NULL || password_len < WIFI_CONN_PASSWORD_MIN_LEN ||
         password_len > WIFI_CONN_PASSWORD_MAX_LEN ||
         !password_is_printable_ascii(password, password_len))) {
        return -EINVAL;
    }
    memset(conn->password, 0, sizeof(conn->password));
    if (password_len > 0) {
        memcpy(conn->password, password, password_len);
    }
    conn->password_len = (uint8_t)password_len;
    return 0;
}

int32_t wifi_conn_store_mode(wifi_conn_t *conn, uint8_t mode)
{
    if (mode >= WIFI_MODE_COUNT) {
        return -EINVAL;
    }
    conn->mode = mode;
    return 0;
}

int32_t wifi_conn_store_ap_channel(wifi_conn_t *conn, uint8_t channel)
{
    if (channel < WIFI_CONN_AP_CHANNEL_MIN || channel > WIFI_CONN_AP_CHANNEL_MAX) {
        return -EINVAL;
    }
    conn->ap_channel = channel;
    return 0;
}

int32_t wifi_conn_store_country(wifi_conn_t *conn, const char *code, size_t len)
{
    if (wifi_country_channel_count(code, len) == 0) {
        return -EINVAL;
    }
    memcpy(conn->country, code, WIFI_COUNTRY_CODE_LEN);
    conn->country[WIFI_COUNTRY_CODE_LEN] = '\0';
    return 0;
}

int32_t wifi_conn_check(const wifi_conn_t *conn, const char **why)
{
    if (conn->ssid_len == 0) {
        *why = "no SSID set";
        return -ENOENT;
    }
    if (conn->mode == WIFI_MODE_AP) {
        if (conn->ap_channel > wifi_country_channel_count(conn->country, WIFI_COUNTRY_CODE_LEN)) {
            *why = "AP channel not allowed in this country";
            return -EINVAL;
        }
        /* The SDK takes the SSID of an AP as a C string */
        if (memchr(conn->ssid, '\0', conn->ssid_len) != NULL) {
            *why = "AP SSID with a NUL byte";
            return -EINVAL;
        }
    }
    return 0;
}

int32_t wifi_conn_begin(wifi_conn_t *conn)
{
    if (conn->ssid_len == 0) {
        return -ENOENT;
    }
    conn->active = true;
    set_joined(conn, false);
    conn->running_mode = conn->mode;
    conn->running_channel = conn->ap_channel;
    if (conn->running_mode != WIFI_MODE_AP) {
        /* A stop asked for that gave no event is forgotten. AP events do
         * not apply to a station link. */
        conn->ap_stops_requested = 0;
    }
    return set_ap_clients(conn, 0) | set_fail_reason(conn, WIFI_CONN_FAIL_NONE) |
           set_state(conn, WIFI_CONN_STATE_CONNECTING);
}

uint8_t wifi_conn_end(wifi_conn_t *conn)
{
    conn->active = false;
    set_joined(conn, false);
    return set_ap_clients(conn, 0) | set_state(conn, WIFI_CONN_STATE_IDLE);
}

/* Whether a station event applies: a station link is active. Otherwise the
 * state goes to idle when no link is active. */
static bool station_event(wifi_conn_t *conn, uint8_t *changed)
{
    *changed = 0;
    if (!conn->active) {
        *changed = set_state(conn, WIFI_CONN_STATE_IDLE);
        return false;
    }
    return conn->running_mode == WIFI_MODE_STATION;
}

static bool ap_event(wifi_conn_t *conn, uint8_t *changed)
{
    *changed = 0;
    if (!conn->active) {
        *changed = set_state(conn, WIFI_CONN_STATE_IDLE);
        return false;
    }
    return conn->running_mode == WIFI_MODE_AP;
}

uint8_t wifi_conn_on_connecting(wifi_conn_t *conn)
{
    uint8_t changed;

    /* A join starts after the leave: its disconnect, if any, is in. The SDK
     * did not post this event in tests on hardware, see
     * wifi_conn_on_connected(). */
    conn->sta_leave_requested = false;
    if (!station_event(conn, &changed)) {
        return changed;
    }
    set_joined(conn, false);
    /* Failed means trying to reconnect: the SDK joins again on its own
     * while the link is active, so a rejoin keeps it. */
    if (conn->state == WIFI_CONN_STATE_FAILED) {
        return 0;
    }
    return set_state(conn, WIFI_CONN_STATE_CONNECTING);
}

uint8_t wifi_conn_on_connected(wifi_conn_t *conn)
{
    uint8_t changed;

    /* A join is done, so the disconnect of a leave before it is in, or none
     * comes: a leave while the SDK is between two of its own joins gives
     * none. Otherwise the next loss would be taken for that leave. */
    conn->sta_leave_requested = false;
    if (!station_event(conn, &changed)) {
        return changed;
    }
    set_joined(conn, true);
    /* A join after a failure clears it. */
    return set_fail_reason(conn, WIFI_CONN_FAIL_NONE) | set_state(conn, WIFI_CONN_STATE_CONNECTED);
}

uint8_t wifi_conn_on_disconnect(wifi_conn_t *conn, uint16_t status_code)
{
    uint8_t changed;
    const bool requested = conn->sta_leave_requested;

    conn->sta_leave_requested = false;
    if (!station_event(conn, &changed)) {
        return changed;
    }
    if (requested) {
        return 0;
    }
    uint8_t reason = wifi_conn_fail_reason_of(status_code, conn->joined);
    /* After a failed authentication wpa_supplicant leaves the network out of
     * the next joins for 10 s and more, which the SDK reports as not found. */
    if (reason == WIFI_CONN_FAIL_NOT_FOUND && conn->state == WIFI_CONN_STATE_FAILED &&
        conn->fail_reason == WIFI_CONN_FAIL_AUTH) {
        reason = WIFI_CONN_FAIL_AUTH;
    }
    changed = fail(conn, reason);
    set_joined(conn, false);
    return changed;
}

uint8_t wifi_conn_on_ap_silence(wifi_conn_t *conn, uint32_t silent_ms, uint32_t now_ms, bool *probe)
{
    *probe = false;
    if (!conn->active || !conn->joined || conn->running_mode != WIFI_MODE_STATION) {
        return 0;
    }
    if (!conn->watched) {
        conn->watched = true;
        conn->watched_since_ms = now_ms;
    }
    if (!conn->silent) {
        const uint32_t watched_ms = now_ms - conn->watched_since_ms;
        if (silent_ms > watched_ms) {
            silent_ms = watched_ms;
        }
        if (silent_ms < WIFI_CONN_LOST_MS) {
            *probe = silent_ms >= WIFI_CONN_PROBE_MS;
            return 0;
        }
        conn->silent = true;
        conn->heard = false;
        return fail(conn, WIFI_CONN_FAIL_LOST);
    }
    if (silent_ms >= WIFI_CONN_HEARD_MS) {
        conn->heard = false;
        return 0;
    }
    if (!conn->heard) {
        conn->heard = true;
        conn->heard_since_ms = now_ms;
    }
    if (now_ms - conn->heard_since_ms < WIFI_CONN_RECOVERED_MS) {
        /* An AP that restarted is heard too, but has forgotten the deck. The
         * answer to the probe makes the SDK leave before the link is shown
         * as connected. */
        *probe = true;
        return 0;
    }
    /* Watch from now on, as after a join. */
    set_joined(conn, true);
    return set_fail_reason(conn, WIFI_CONN_FAIL_NONE) | set_state(conn, WIFI_CONN_STATE_CONNECTED);
}

void wifi_conn_expect_sta_leave(wifi_conn_t *conn)
{
    conn->sta_leave_requested = true;
}

void wifi_conn_expect_ap_stop(wifi_conn_t *conn)
{
    if (conn->ap_stops_requested < UINT8_MAX) {
        conn->ap_stops_requested++;
    }
}

void wifi_conn_cancel_ap_stop(wifi_conn_t *conn)
{
    if (conn->ap_stops_requested > 0) {
        conn->ap_stops_requested--;
    }
}

uint8_t wifi_conn_on_ap_started(wifi_conn_t *conn)
{
    uint8_t changed;

    if (!ap_event(conn, &changed)) {
        return changed;
    }
    return set_state(conn, WIFI_CONN_STATE_CONNECTED);
}

uint8_t wifi_conn_on_ap_stopped(wifi_conn_t *conn)
{
    uint8_t changed;

    if (conn->ap_stops_requested > 0) {
        conn->ap_stops_requested--;
        return 0;
    }
    if (!ap_event(conn, &changed)) {
        return changed;
    }
    const uint8_t reason =
        conn->state == WIFI_CONN_STATE_CONNECTED ? WIFI_CONN_FAIL_OTHER : WIFI_CONN_FAIL_AP_START;
    return set_ap_clients(conn, 0) | fail(conn, reason);
}

uint8_t wifi_conn_on_ap_start_failed(wifi_conn_t *conn)
{
    uint8_t changed;

    if (!ap_event(conn, &changed)) {
        return changed;
    }
    return fail(conn, WIFI_CONN_FAIL_AP_START);
}

uint8_t wifi_conn_on_ap_station_joined(wifi_conn_t *conn)
{
    uint8_t changed;

    if (!ap_event(conn, &changed) || conn->ap_clients == UINT8_MAX) {
        return changed;
    }
    return set_ap_clients(conn, (uint8_t)(conn->ap_clients + 1));
}

uint8_t wifi_conn_on_ap_station_left(wifi_conn_t *conn)
{
    uint8_t changed;

    if (!ap_event(conn, &changed) || conn->ap_clients == 0) {
        return changed;
    }
    return set_ap_clients(conn, (uint8_t)(conn->ap_clients - 1));
}

wifi_conn_fail_reason_t wifi_conn_fail_reason_of(uint16_t status_code, bool joined)
{
    if (joined) {
        return WIFI_CONN_FAIL_LOST;
    }
    switch (status_code) {
    case WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL:
        return WIFI_CONN_FAIL_NOT_FOUND;
    case WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_CONNECTION:
        /* Sent by the AP for a wrong password. */
    case WIFI_CONN_CODE_AUTHENTICATION_FAILURE:
    case WIFI_CONN_CODE_4WAY_HANDSHAKE_PSK_TIMEOUT:
    case WIFI_CONN_CODE_NETWORK_SECURITY_NOMATCH:
        return WIFI_CONN_FAIL_AUTH;
    default:
        return WIFI_CONN_FAIL_OTHER;
    }
}

const char *wifi_conn_status_text(uint16_t status_code)
{
    /* WLAN_FW_* in qcc74x_macsw/include/export/qcc74x_fw_api.h */
    switch (status_code) {
    case 2:
    case 3:
        return "authentication failed";
    case 5:
        return "access point refused the connection";
    case 6:
    case 7:
        return "disconnected by the access point";
    case 8:
        return "authentication timed out";
    case 11:
        return "no answer from the access point";
    case 12:
        return "access point not found";
    case 16:
        return "access point lost";
    case 17:
        return "security type does not match";
    case 18:
        return "wrong key length";
    case 19:
    case 20:
        /* The supplicant left: also after a lost SA Query, when the AP
         * restarted. The deck's own leave is not reported. */
        return "left by the WiFi stack";
    case 21:
    case 22:
        return "connection lost";
    default:
        return "connection failed";
    }
}

static void notify_changes(uint8_t changed)
{
    if (changed & WIFI_CONN_CHANGED_FAIL_REASON) {
        apiservice_notify("wifi.fail_reason");
    }
    if (changed & WIFI_CONN_CHANGED_STATE) {
        apiservice_notify("wifi.state");
    }
    if (changed & WIFI_CONN_CHANGED_AP_CLIENTS) {
        apiservice_notify("wifi.ap_clients");
    }
}

int32_t wifi_conn_init(void)
{
    s_ready = false;
    s_network_lock = xSemaphoreCreateMutexStatic(&s_network_lock_storage);
    if (s_network_lock == NULL) {
        CONSOLE_ERROR(WIFI, "Failed to create the network lock");
        return -1;
    }
    s_conn_lock = xSemaphoreCreateMutexStatic(&s_conn_lock_storage);
    if (s_conn_lock == NULL) {
        CONSOLE_ERROR(WIFI, "Failed to create the connection lock");
        return -1;
    }
    wifi_conn_reset(&s_conn);
    return 0;
}

void wifi_conn_set_ready(void)
{
    s_ready = true;
}

int32_t wifi_conn_set_ssid(const uint8_t *ssid, size_t len)
{
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    int32_t err = wifi_conn_store_ssid(&s_conn, ssid, len);
    xSemaphoreGive(s_conn_lock);
    return err;
}

int32_t wifi_conn_get_ssid(uint8_t *ssid, size_t size, size_t *len)
{
    if (ssid == NULL || len == NULL || size < WIFI_CONN_SSID_MAX_LEN) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    memcpy(ssid, s_conn.ssid, s_conn.ssid_len);
    *len = s_conn.ssid_len;
    xSemaphoreGive(s_conn_lock);
    return 0;
}

int32_t wifi_conn_set_password(const char *password, size_t len)
{
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    int32_t err = wifi_conn_store_password(&s_conn, password, len);
    xSemaphoreGive(s_conn_lock);
    return err;
}

int32_t wifi_conn_set_mode(uint8_t mode)
{
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    int32_t err = wifi_conn_store_mode(&s_conn, mode);
    xSemaphoreGive(s_conn_lock);
    return err;
}

int32_t wifi_conn_get_mode(uint8_t *mode)
{
    if (mode == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    *mode = s_conn.mode;
    xSemaphoreGive(s_conn_lock);
    return 0;
}

int32_t wifi_conn_set_ap_channel(uint8_t channel)
{
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    int32_t err = wifi_conn_store_ap_channel(&s_conn, channel);
    xSemaphoreGive(s_conn_lock);
    return err;
}

int32_t wifi_conn_get_ap_channel(uint8_t *channel)
{
    if (channel == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    *channel = s_conn.ap_channel;
    xSemaphoreGive(s_conn_lock);
    return 0;
}

int32_t wifi_conn_set_country(const char *code, size_t len)
{
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    int32_t err = wifi_conn_store_country(&s_conn, code, len);
    xSemaphoreGive(s_conn_lock);
    return err;
}

int32_t wifi_conn_get_country(char code[WIFI_COUNTRY_CODE_LEN])
{
    if (code == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    memcpy(code, s_conn.country, WIFI_COUNTRY_CODE_LEN);
    xSemaphoreGive(s_conn_lock);
    return 0;
}

/* Give the SDK the country, a code of wifi_country.h, NUL-terminated, if it
 * has another one. The SDK then allows its channels, to scan, to join and
 * for an AP. Called with s_network_lock held, not the connection lock, while
 * no link runs. */
static int32_t apply_country(const char *country)
{
    char current[WIFI_COUNTRY_CODE_LEN + 1] = { 0 };
    char code[WIFI_COUNTRY_CODE_LEN + 1];

    if (wifi_mgmr_get_country_code(current) == 0 && memcmp(current, country, WIFI_COUNTRY_CODE_LEN) == 0) {
        return 0;
    }
    /* The SDK takes a non-const pointer */
    memcpy(code, country, sizeof(code));
    if (wifi_mgmr_set_country_code(code) != 0) {
        CONSOLE_ERROR(WIFI, "The country %s could not be set", code);
        return -EIO;
    }
    CONSOLE_INFO(WIFI, "Country %s, channels 1 to %u", code,
                 (unsigned)wifi_country_channel_count(code, WIFI_COUNTRY_CODE_LEN));
    return 0;
}

/* Leave the network, or stop a join that is running. Called with
 * s_network_lock held. */
static void leave(void)
{
    if (wifi_sta_disconnect() != 0) {
        /* Not connected, but a join may still be running; stop it. */
        fhost_wpa_remove_vif(0);
    }
}

/* Stop the running link. Called with s_network_lock held, not the
 * connection lock. */
static int32_t stop_link(uint8_t mode)
{
    int32_t err = 0;

    if (mode == WIFI_MODE_AP) {
        xSemaphoreTake(s_conn_lock, portMAX_DELAY);
        wifi_conn_expect_ap_stop(&s_conn);
        xSemaphoreGive(s_conn_lock);
        if (wifi_mgmr_ap_stop() != 0) {
            /* No stop event will come */
            xSemaphoreTake(s_conn_lock, portMAX_DELAY);
            wifi_conn_cancel_ap_stop(&s_conn);
            xSemaphoreGive(s_conn_lock);
            err = -EIO;
        }
    } else {
        xSemaphoreTake(s_conn_lock, portMAX_DELAY);
        wifi_conn_expect_sta_leave(&s_conn);
        xSemaphoreGive(s_conn_lock);
        if (wifi_mgmr_sta_autoconnect_disable() != 0) {
            err = -EIO;
        }
        leave();
    }
    return err;
}

/* Clear a copy of the password, also where the compiler sees no later read. */
static void wipe(void *data, size_t size)
{
    volatile uint8_t *bytes = data;
    while (size-- > 0) {
        *bytes++ = 0;
    }
}

static int32_t start_station(const wifi_conn_t *settings)
{
    wifi_mgmr_sta_connect_params_t params = { 0 };
    int32_t err = 0;

    memcpy(params.ssid, settings->ssid, settings->ssid_len);
    params.ssid_len = settings->ssid_len;
    memcpy(params.key, settings->password, settings->password_len);
    params.key_len = settings->password_len;
    /* The network module runs DHCP, so that it keeps asking without dropping
     * the link, and sends the hostname. */
    params.use_dhcp = 0;
    /* Full scan so the best AP is picked, not the first SSID match */
    params.scan_mode = 1;
    /* Protected management frames optional, as ieee80211w=1: a WPA2/WPA3
     * network may let the join use WPA3-SAE, which needs them, and refuses
     * the association without. */
    params.pmf_cfg = 1;

    CONSOLE_INFO(WIFI, "Connecting to \"%.*s\"", (int)params.ssid_len, (const char *)params.ssid);
    /* A frame to the AP at least every 5 s: an AP that restarted answers it
     * with a deauthentication, so that the deck notices within seconds even
     * when idle, also with protected management frames (see docs/wifi.md). */
    if (wifi_mgmr_sta_keepalive_time_set(WIFI_CONN_KEEPALIVE_S) != 0) {
        CONSOLE_WARN(WIFI, "Keep-alive not set");
    }
    if (wifi_mgmr_sta_connect(&params) != 0) {
        err = -EIO;
    } else if (wifi_mgmr_sta_autoconnect_enable() != 0) {
        leave();
        err = -EIO;
    }
    wipe(&params, sizeof(params));
    return err;
}

static int32_t start_ap(const wifi_conn_t *settings)
{
    wifi_mgmr_ap_params_t params = { 0 };
    char ssid[WIFI_CONN_SSID_MAX_LEN + 1] = { 0 };

    memcpy(ssid, settings->ssid, settings->ssid_len);
    params.ssid = ssid;
    if (settings->password_len > 0) {
        /* wifi_conn_t keeps the password NUL-terminated */
        params.key = (char *)settings->password;
        params.akm = WIFI_CONN_AKM_WPA2;
    }
    params.channel = settings->running_channel;
    /* The network module sets the address and runs the DHCP server. */
    params.use_dhcpd = false;

    CONSOLE_INFO(WIFI, "Starting the access point \"%s\" on channel %u", ssid,
                 (unsigned)params.channel);
    int ret = wifi_mgmr_ap_start(&params);
    memset(&params, 0, sizeof(params));
    return ret == 0 ? 0 : -EIO;
}

int32_t wifi_conn_connect(const char **why)
{
    static const char *s_unused_why;
    wifi_conn_t settings;
    bool was_active;
    uint8_t was_mode;
    int32_t changed;
    int32_t err;

    if (why == NULL) {
        why = &s_unused_why;
    }
    if (!s_ready) {
        return -EAGAIN;
    }
    xSemaphoreTake(s_network_lock, portMAX_DELAY);

    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    err = wifi_conn_check(&s_conn, why);
    const uint8_t mode = s_conn.mode;
    xSemaphoreGive(s_conn_lock);
    if (err == 0) {
        err = network_prepare(mode == WIFI_MODE_AP ? NETWORK_LINK_AP : NETWORK_LINK_STATION, why);
    }
    if (err != 0) {
        xSemaphoreGive(s_network_lock);
        return err;
    }

    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    was_active = s_conn.active;
    was_mode = s_conn.running_mode;
    changed = wifi_conn_begin(&s_conn);
    settings = s_conn;
    xSemaphoreGive(s_conn_lock);

    if (was_active) {
        network_set_link_down();
        stop_link(was_mode);
    }
    s_password_rejected = false;

    /* The country is applied while no link runs */
    if (settings.running_mode == WIFI_MODE_AP) {
        if (apply_country(settings.country) != 0 || start_ap(&settings) != 0) {
            /* Reported on the state, as a failure after the start */
            xSemaphoreTake(s_conn_lock, portMAX_DELAY);
            changed |= wifi_conn_on_ap_start_failed(&s_conn);
            xSemaphoreGive(s_conn_lock);
            CONSOLE_ERROR(WIFI, "The access point could not start");
        }
    } else {
        err = apply_country(settings.country);
        if (err == 0) {
            err = start_station(&settings);
        }
        if (err != 0) {
            xSemaphoreTake(s_conn_lock, portMAX_DELAY);
            changed |= wifi_conn_end(&s_conn);
            xSemaphoreGive(s_conn_lock);
        }
    }
    wipe(&settings, sizeof(settings));
    xSemaphoreGive(s_network_lock);

    notify_changes((uint8_t)changed);
    return err;
}

int32_t wifi_conn_prepare_scan(void)
{
    char country[WIFI_COUNTRY_CODE_LEN + 1];
    bool active;
    int32_t err = 0;

    if (!s_ready) {
        /* The SDK refuses the scan as well */
        return 0;
    }
    xSemaphoreTake(s_network_lock, portMAX_DELAY);
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    active = s_conn.active;
    memcpy(country, s_conn.country, sizeof(country));
    xSemaphoreGive(s_conn_lock);
    if (!active) {
        err = apply_country(country);
    }
    xSemaphoreGive(s_network_lock);
    return err;
}

int32_t wifi_conn_disconnect(void)
{
    uint8_t changed;
    bool was_active;
    uint8_t was_mode;
    int32_t err = 0;

    xSemaphoreTake(s_network_lock, portMAX_DELAY);

    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    was_active = s_conn.active;
    was_mode = s_conn.running_mode;
    changed = wifi_conn_end(&s_conn);
    xSemaphoreGive(s_conn_lock);

    network_set_link_down();
    if (s_ready && was_active) {
        err = stop_link(was_mode);
    } else if (s_ready && wifi_mgmr_sta_autoconnect_disable() != 0) {
        err = -EIO;
    }
    xSemaphoreGive(s_network_lock);

    CONSOLE_INFO(WIFI, "Disconnected on request");
    notify_changes(changed);
    return err;
}

int32_t wifi_conn_get_state(uint8_t *state)
{
    if (state == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    *state = s_conn.state;
    xSemaphoreGive(s_conn_lock);
    return 0;
}

int32_t wifi_conn_get_fail_reason(uint8_t *reason)
{
    if (reason == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    *reason = s_conn.fail_reason;
    xSemaphoreGive(s_conn_lock);
    return 0;
}

int32_t wifi_conn_get_ap_clients(uint8_t *count)
{
    if (count == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    *count = s_conn.ap_clients;
    xSemaphoreGive(s_conn_lock);
    return 0;
}

int32_t wifi_conn_get_link(uint8_t *mode, uint8_t *channel, bool *connected)
{
    if (mode == NULL || channel == NULL || connected == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    *mode = s_conn.running_mode;
    *channel = s_conn.running_channel;
    *connected = s_conn.active && s_conn.state == WIFI_CONN_STATE_CONNECTED;
    xSemaphoreGive(s_conn_lock);
    return 0;
}

bool wifi_conn_get_ap_active(void)
{
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    bool active = s_conn.active && s_conn.running_mode == WIFI_MODE_AP;
    xSemaphoreGive(s_conn_lock);
    return active;
}

/* The network follows the link. Called with s_network_lock held, not the
 * connection lock. */
static void update_network(uint8_t mode, uint8_t old_state, uint8_t state)
{
    if (state == WIFI_CONN_STATE_CONNECTED && old_state != WIFI_CONN_STATE_CONNECTED) {
        network_set_link_up(wifi_get_netif(mode));
    } else if (state != WIFI_CONN_STATE_CONNECTED && old_state == WIFI_CONN_STATE_CONNECTED) {
        network_set_link_down();
    }
}

static void report_disconnect(uint16_t status_code, uint8_t state, uint8_t changed, bool was_joined,
                              const uint8_t *ssid, uint8_t ssid_len)
{
    if (state != WIFI_CONN_STATE_FAILED || (changed & WIFI_CONN_CHANGED_STATE) == 0) {
        return;
    }
    if (was_joined) {
        CONSOLE_WARN(WIFI, "Disconnected, %s (%u)", wifi_conn_status_text(status_code),
                     (unsigned)status_code);
    } else {
        CONSOLE_ERROR(WIFI, "Connecting to \"%.*s\" failed, %s (%u)", (int)ssid_len, (const char *)ssid,
                      wifi_conn_status_text(status_code), (unsigned)status_code);
    }
}

void wifi_conn_password_rejected(void)
{
    s_password_rejected = true;
}

/* The status code of a disconnect, with a wrong WPA3 password told from the
 * other disconnects by the AP during a join. */
static uint16_t resolve_status_code(uint16_t status_code)
{
    if (status_code == WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_NOT_CONNECTION) {
        if (!s_password_rejected) {
            vTaskDelay(pdMS_TO_TICKS(WIFI_CONN_REJECTED_WAIT_MS));
        }
        if (s_password_rejected) {
            status_code = WIFI_CONN_CODE_AUTHENTICATION_FAILURE;
        }
    }
    s_password_rejected = false;
    return status_code;
}

void wifi_conn_handle_event(uint32_t code, uint16_t status_code)
{
    uint8_t changed = 0;
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];

    if (code == CODE_WIFI_ON_DISCONNECT) {
        status_code = resolve_status_code(status_code);
    }

    /* Serialized with the start and the stop, so that the network follows
     * the link in order. */
    xSemaphoreTake(s_network_lock, portMAX_DELAY);
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    const bool was_joined = s_conn.joined;
    const uint8_t old_state = s_conn.state;
    const uint8_t ssid_len = s_conn.ssid_len;
    memcpy(ssid, s_conn.ssid, ssid_len);
    switch (code) {
    case CODE_WIFI_ON_CONNECTING:
        changed = wifi_conn_on_connecting(&s_conn);
        break;
    case CODE_WIFI_ON_CONNECTED:
        changed = wifi_conn_on_connected(&s_conn);
        break;
    case CODE_WIFI_ON_DISCONNECT:
        changed = wifi_conn_on_disconnect(&s_conn, status_code);
        break;
    case CODE_WIFI_ON_AP_STARTED:
        changed = wifi_conn_on_ap_started(&s_conn);
        break;
    case CODE_WIFI_ON_AP_STOPPED:
        changed = wifi_conn_on_ap_stopped(&s_conn);
        break;
    case CODE_WIFI_ON_AP_STA_ADD:
        changed = wifi_conn_on_ap_station_joined(&s_conn);
        break;
    case CODE_WIFI_ON_AP_STA_DEL:
        changed = wifi_conn_on_ap_station_left(&s_conn);
        break;
    default:
        break;
    }
    const uint8_t state = s_conn.state;
    const uint8_t mode = s_conn.running_mode;
    xSemaphoreGive(s_conn_lock);

    if (state == WIFI_CONN_STATE_CONNECTED && old_state != WIFI_CONN_STATE_CONNECTED) {
        if (mode == WIFI_MODE_AP) {
            CONSOLE_INFO(WIFI, "Access point started");
        } else {
            CONSOLE_INFO(WIFI, "Connected to \"%.*s\"", (int)ssid_len, (const char *)ssid);
        }
    }
    update_network(mode, old_state, state);
    xSemaphoreGive(s_network_lock);

    if (code == CODE_WIFI_ON_DISCONNECT) {
        report_disconnect(status_code, state, changed, was_joined, ssid, ssid_len);
    } else if (code == CODE_WIFI_ON_AP_STOPPED && state == WIFI_CONN_STATE_FAILED &&
               (changed & WIFI_CONN_CHANGED_STATE) != 0) {
        CONSOLE_ERROR(WIFI, "The access point stopped");
    }
    notify_changes(changed);
}

void wifi_conn_check_ap(void)
{
    uint32_t silent_ms;
    bool probe = false;
    uint8_t changed = 0;

    /* Serialized as in wifi_conn_handle_event(). */
    xSemaphoreTake(s_network_lock, portMAX_DELAY);
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    const uint8_t old_state = s_conn.state;
    if (s_conn.joined && wifi_get_ap_silence(&silent_ms) == 0) {
        changed = wifi_conn_on_ap_silence(&s_conn, silent_ms,
                                          (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS), &probe);
    }
    const uint8_t state = s_conn.state;
    xSemaphoreGive(s_conn_lock);

    update_network(WIFI_MODE_STATION, old_state, state);
    if (probe) {
        wifi_send_probe();
    }
    xSemaphoreGive(s_network_lock);

    if (changed & WIFI_CONN_CHANGED_STATE) {
        if (state == WIFI_CONN_STATE_CONNECTED) {
            CONSOLE_INFO(WIFI, "Access point heard again");
        } else {
            CONSOLE_WARN(WIFI, "Network lost, nothing heard from the access point for %u s",
                         (unsigned)(WIFI_CONN_LOST_MS / 1000u));
        }
    }
    notify_changes(changed);
}

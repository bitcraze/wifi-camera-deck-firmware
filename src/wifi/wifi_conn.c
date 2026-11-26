#include "wifi_conn.h"

#include <errno.h>
#include <string.h>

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

void wifi_conn_init(wifi_conn_t *conn)
{
    memset(conn, 0, sizeof(*conn));
    conn->state = WIFI_CONN_STATE_DISCONNECTED;
    conn->fail_reason = WIFI_CONN_FAIL_NONE;
}

int32_t wifi_conn_set_ssid(wifi_conn_t *conn, const uint8_t *ssid, size_t ssid_len)
{
    if (ssid == NULL || ssid_len == 0 || ssid_len > WIFI_CONN_SSID_MAX_LEN) {
        return -EINVAL;
    }
    memset(conn->ssid, 0, sizeof(conn->ssid));
    memcpy(conn->ssid, ssid, ssid_len);
    conn->ssid_len = (uint8_t)ssid_len;
    return 0;
}

int32_t wifi_conn_set_password(wifi_conn_t *conn, const char *password, size_t password_len)
{
    if (password_len != 0 &&
        (password == NULL || password_len < WIFI_CONN_PASSWORD_MIN_LEN ||
         password_len > WIFI_CONN_PASSWORD_MAX_LEN || memchr(password, '\0', password_len) != NULL)) {
        return -EINVAL;
    }
    memset(conn->password, 0, sizeof(conn->password));
    if (password_len > 0) {
        memcpy(conn->password, password, password_len);
    }
    conn->password_len = (uint8_t)password_len;
    return 0;
}

int32_t wifi_conn_begin(wifi_conn_t *conn)
{
    if (conn->ssid_len == 0) {
        return -ENOENT;
    }
    conn->active = true;
    conn->joined = false;
    return set_fail_reason(conn, WIFI_CONN_FAIL_NONE) | set_state(conn, WIFI_CONN_STATE_CONNECTING);
}

uint8_t wifi_conn_end(wifi_conn_t *conn)
{
    conn->active = false;
    conn->joined = false;
    return set_state(conn, WIFI_CONN_STATE_DISCONNECTED);
}

uint8_t wifi_conn_on_connecting(wifi_conn_t *conn)
{
    if (!conn->active) {
        return set_state(conn, WIFI_CONN_STATE_DISCONNECTED);
    }
    conn->joined = false;
    return set_state(conn, WIFI_CONN_STATE_CONNECTING);
}

uint8_t wifi_conn_on_connected(wifi_conn_t *conn, uint32_t now_ms)
{
    if (!conn->active) {
        return set_state(conn, WIFI_CONN_STATE_DISCONNECTED);
    }
    conn->joined = true;
    conn->connected_ms = now_ms;
    return set_state(conn, WIFI_CONN_STATE_CONNECTED);
}

uint8_t wifi_conn_on_got_ip(wifi_conn_t *conn)
{
    if (!conn->active) {
        return set_state(conn, WIFI_CONN_STATE_DISCONNECTED);
    }
    /* A late address after a DHCP timeout clears the failure. */
    return set_fail_reason(conn, WIFI_CONN_FAIL_NONE) | set_state(conn, WIFI_CONN_STATE_GOT_IP);
}

uint8_t wifi_conn_on_lost_ip(wifi_conn_t *conn, uint32_t now_ms)
{
    if (!conn->active) {
        return set_state(conn, WIFI_CONN_STATE_DISCONNECTED);
    }
    if (conn->state != WIFI_CONN_STATE_GOT_IP) {
        return 0;
    }
    conn->connected_ms = now_ms;
    return set_state(conn, WIFI_CONN_STATE_CONNECTED);
}

uint8_t wifi_conn_on_disconnect(wifi_conn_t *conn, uint16_t status_code)
{
    if (!conn->active) {
        return set_state(conn, WIFI_CONN_STATE_DISCONNECTED);
    }
    if (status_code == WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH ||
        status_code == WIFI_CONN_CODE_DISCONNECT_BY_USER_NO_DEAUTH) {
        return 0;
    }
    /* Set before the state, so that a client that sees failed reads the
     * reason of this failure. */
    uint8_t changed = set_fail_reason(conn, wifi_conn_fail_reason_of(status_code, conn->joined));
    conn->joined = false;
    return changed | set_state(conn, WIFI_CONN_STATE_FAILED);
}

uint8_t wifi_conn_check_dhcp_timeout(wifi_conn_t *conn, uint32_t now_ms)
{
    if (!conn->active || conn->state != WIFI_CONN_STATE_CONNECTED ||
        (uint32_t)(now_ms - conn->connected_ms) < WIFI_CONN_DHCP_TIMEOUT_MS) {
        return 0;
    }
    return set_fail_reason(conn, WIFI_CONN_FAIL_NO_IP) | set_state(conn, WIFI_CONN_STATE_FAILED);
}

wifi_conn_fail_reason_t wifi_conn_fail_reason_of(uint16_t status_code, bool joined)
{
    switch (status_code) {
    case WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL:
        return WIFI_CONN_FAIL_AP_NOT_FOUND;
    case WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_CONNECTION:
        /* Sent by the AP for a wrong password, before the join completes. */
        return joined ? WIFI_CONN_FAIL_OTHER : WIFI_CONN_FAIL_AUTH;
    case WIFI_CONN_CODE_AUTHENTICATION_FAILURE:
    case WIFI_CONN_CODE_4WAY_HANDSHAKE_PSK_TIMEOUT:
    case WIFI_CONN_CODE_NETWORK_SECURITY_NOMATCH:
        return WIFI_CONN_FAIL_AUTH;
    default:
        return WIFI_CONN_FAIL_OTHER;
    }
}

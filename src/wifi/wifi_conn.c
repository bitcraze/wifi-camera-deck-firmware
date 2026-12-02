#include "wifi_conn.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "timers.h"
#include "wifi_mgmr_ext.h"
#include "fhost_wpa.h"

#include "apiservice.h"
#include "consoleservice.h"

/* The WiFi manager is initialized and can join a network. */
static volatile bool s_ready;

/* Guards the SDK calls that leave and join a network, so that they are not
 * interleaved. */
static SemaphoreHandle_t s_network_lock;
static StaticSemaphore_t s_network_lock_storage;

/* Guards s_conn. */
static SemaphoreHandle_t s_conn_lock;
static StaticSemaphore_t s_conn_lock_storage;
static wifi_conn_t       s_conn;

/* Runs out when a join has been connected without an IP address for
 * WIFI_CONN_DHCP_TIMEOUT_MS. */
static TimerHandle_t     s_dhcp_timer;
static StaticTimer_t     s_dhcp_timer_storage;
static wifi_conn_dhcp_timeout_fn_t s_on_dhcp_timeout;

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

void wifi_conn_reset(wifi_conn_t *conn)
{
    memset(conn, 0, sizeof(*conn));
    conn->state = WIFI_CONN_STATE_DISCONNECTED;
    conn->fail_reason = WIFI_CONN_FAIL_NONE;
}

int32_t wifi_conn_store_ssid(wifi_conn_t *conn, const uint8_t *ssid, size_t ssid_len)
{
    if (ssid == NULL || ssid_len == 0 || ssid_len > WIFI_CONN_SSID_MAX_LEN) {
        return -EINVAL;
    }
    memset(conn->ssid, 0, sizeof(conn->ssid));
    memcpy(conn->ssid, ssid, ssid_len);
    conn->ssid_len = (uint8_t)ssid_len;
    return 0;
}

int32_t wifi_conn_store_password(wifi_conn_t *conn, const char *password, size_t password_len)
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
    /* Failed means trying to reconnect (auto-reconnect is assumed on while a
     * join is active), so a rejoin keeps it. */
    if (conn->state == WIFI_CONN_STATE_FAILED) {
        return 0;
    }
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
    /* Assumes auto-reconnect is on while a join is active, so that failed
     * means trying to reconnect. Set the reason before the state, so that a
     * client that sees failed reads the reason of this failure. */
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
    /* Assumes auto-reconnect is on while a join is active, so that failed
     * means trying to reconnect. */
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
        return "disconnected on request";
    case 21:
    case 22:
        return "connection lost";
    default:
        return "connection failed";
    }
}

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void notify_changes(uint8_t changed)
{
    if (changed & WIFI_CONN_CHANGED_FAIL_REASON) {
        apiservice_notify("wifi.fail_reason");
    }
    if (changed & WIFI_CONN_CHANGED_STATE) {
        apiservice_notify("wifi.state");
    }
}

/* Runs in the timer task: hand the timeout over, without blocking. */
static void dhcp_timer_expired(TimerHandle_t timer)
{
    (void)timer;
    s_on_dhcp_timeout();
}

void wifi_conn_handle_dhcp_timeout(void)
{
    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    uint8_t changed = wifi_conn_check_dhcp_timeout(&s_conn, now_ms());
    xSemaphoreGive(s_conn_lock);
    if (changed) {
        CONSOLE_ERROR(WIFI, "No IP address received");
    }
    notify_changes(changed);
}

int32_t wifi_conn_init(wifi_conn_dhcp_timeout_fn_t on_dhcp_timeout)
{
    s_ready = false;
    s_on_dhcp_timeout = on_dhcp_timeout;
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
    s_dhcp_timer = xTimerCreateStatic("dhcp", pdMS_TO_TICKS(WIFI_CONN_DHCP_TIMEOUT_MS), pdFALSE, NULL,
                                      dhcp_timer_expired, &s_dhcp_timer_storage);
    if (s_dhcp_timer == NULL) {
        CONSOLE_ERROR(WIFI, "Failed to create the DHCP timer");
        return -1;
    }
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

/* Leave the network, or stop a join that is running. Called with
 * s_network_lock held. */
static void leave(void)
{
    if (wifi_sta_disconnect() != 0) {
        /* Not connected, but a join may still be running; stop it. */
        fhost_wpa_remove_vif(0);
    }
}

int32_t wifi_conn_connect(void)
{
    wifi_mgmr_sta_connect_params_t conn_param = { 0 };
    bool was_active;
    int32_t changed;
    int32_t err = 0;

    if (!s_ready) {
        return -EAGAIN;
    }
    xSemaphoreTake(s_network_lock, portMAX_DELAY);

    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    was_active = s_conn.active;
    changed = wifi_conn_begin(&s_conn);
    if (changed >= 0) {
        memcpy(conn_param.ssid, s_conn.ssid, s_conn.ssid_len);
        conn_param.ssid_len = s_conn.ssid_len;
        memcpy(conn_param.key, s_conn.password, s_conn.password_len);
        conn_param.key_len = s_conn.password_len;
    }
    xSemaphoreGive(s_conn_lock);
    xTimerStop(s_dhcp_timer, 0);

    if (changed < 0) {
        xSemaphoreGive(s_network_lock);
        return changed;
    }

    if (was_active) {
        leave();
    }
    conn_param.use_dhcp = 1;
    /* Full scan so the best AP is picked, not the first SSID match */
    conn_param.scan_mode = 1;

    CONSOLE_INFO(WIFI, "Connecting to \"%.*s\"", (int)conn_param.ssid_len, (const char *)conn_param.ssid);
    if (wifi_mgmr_sta_connect(&conn_param) != 0) {
        err = -EIO;
    } else if (wifi_mgmr_sta_autoconnect_enable() != 0) {
        leave();
        err = -EIO;
    }
    memset(&conn_param, 0, sizeof(conn_param));

    if (err != 0) {
        xSemaphoreTake(s_conn_lock, portMAX_DELAY);
        changed |= wifi_conn_end(&s_conn);
        xSemaphoreGive(s_conn_lock);
    }
    xSemaphoreGive(s_network_lock);

    notify_changes((uint8_t)changed);
    return err;
}

int32_t wifi_conn_disconnect(void)
{
    uint8_t changed;
    bool was_active;
    int32_t err = 0;

    xSemaphoreTake(s_network_lock, portMAX_DELAY);

    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    was_active = s_conn.active;
    changed = wifi_conn_end(&s_conn);
    xSemaphoreGive(s_conn_lock);
    xTimerStop(s_dhcp_timer, 0);

    if (s_ready) {
        if (wifi_mgmr_sta_autoconnect_disable() != 0) {
            err = -EIO;
        }
        if (was_active) {
            leave();
        }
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

void wifi_conn_handle_event(uint32_t code, uint16_t status_code)
{
    uint8_t changed = 0;
    bool was_joined;
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];
    uint8_t ssid_len;

    xSemaphoreTake(s_conn_lock, portMAX_DELAY);
    was_joined = s_conn.joined;
    memcpy(ssid, s_conn.ssid, s_conn.ssid_len);
    ssid_len = s_conn.ssid_len;
    switch (code) {
    case CODE_WIFI_ON_CONNECTING:
        changed = wifi_conn_on_connecting(&s_conn);
        break;
    case CODE_WIFI_ON_CONNECTED:
        changed = wifi_conn_on_connected(&s_conn, now_ms());
        break;
    case CODE_WIFI_ON_GOT_IP:
        changed = wifi_conn_on_got_ip(&s_conn);
        break;
    case CODE_WIFI_ON_LOST_IP:
        changed = wifi_conn_on_lost_ip(&s_conn, now_ms());
        break;
    case CODE_WIFI_ON_DISCONNECT:
        changed = wifi_conn_on_disconnect(&s_conn, status_code);
        break;
    default:
        break;
    }
    uint8_t state = s_conn.state;
    uint8_t reason = s_conn.fail_reason;
    xSemaphoreGive(s_conn_lock);

    if (state == WIFI_CONN_STATE_CONNECTED) {
        xTimerReset(s_dhcp_timer, 0);
    } else {
        xTimerStop(s_dhcp_timer, 0);
    }
    if (code == CODE_WIFI_ON_DISCONNECT) {
        printf("[WIFI] Status code %u, state %u, fail reason %u\r\n", status_code, state, reason);
        if (state == WIFI_CONN_STATE_FAILED && (changed & WIFI_CONN_CHANGED_STATE) != 0) {
            if (was_joined) {
                CONSOLE_WARN(WIFI, "Disconnected, %s (%u)", wifi_conn_status_text(status_code),
                             (unsigned)status_code);
            } else {
                CONSOLE_ERROR(WIFI, "Connecting to \"%.*s\" failed, %s (%u)", (int)ssid_len,
                              (const char *)ssid, wifi_conn_status_text(status_code), (unsigned)status_code);
            }
        }
    } else if (code == CODE_WIFI_ON_LOST_IP && (changed & WIFI_CONN_CHANGED_STATE) != 0) {
        CONSOLE_WARN(WIFI, "IP address lost");
    }
    notify_changes(changed);
}

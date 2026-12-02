#include "wifi_conn.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "timers.h"
#include "wifi_mgmr_ext.h"
#include "fhost_wpa.h"

#include "apiservice.h"

static int s_failures;

#define CHECK(cond_)                                                       \
    do {                                                                   \
        if (!(cond_)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond_);        \
            s_failures++;                                                  \
        }                                                                  \
    } while (0)

#define STATE_AND_REASON (WIFI_CONN_CHANGED_STATE | WIFI_CONN_CHANGED_FAIL_REASON)


/* Fakes of the SDK, FreeRTOS and the API Service, set up and inspected by
 * the tests of the connection runtime. */

#define FAKE_MAX_NOTIFY 16

static int s_fake_locks_held;
static TickType_t s_fake_tick;
static StaticTimer_t *s_fake_timer;
static int s_fake_dhcp_timeout_calls;
static int s_fake_sta_connect_result;
static int s_fake_sta_connect_calls;
static wifi_mgmr_sta_connect_params_t s_fake_sta_connect_params;
static int s_fake_sta_disconnect_result;
static int s_fake_sta_disconnect_calls;
static int s_fake_remove_vif_calls;
static int s_fake_autoconnect_enable_result;
static int s_fake_autoconnect_enable_calls;
static int s_fake_autoconnect_disable_result;
static int s_fake_autoconnect_disable_calls;
static const char *s_fake_notify_paths[FAKE_MAX_NOTIFY];
static int s_fake_notify_calls;

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    storage->taken = false;
    return storage;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t wait)
{
    (void)wait;
    CHECK(!semaphore->taken);
    semaphore->taken = true;
    s_fake_locks_held++;
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    CHECK(semaphore->taken);
    semaphore->taken = false;
    s_fake_locks_held--;
    return pdTRUE;
}

TickType_t xTaskGetTickCount(void)
{
    return s_fake_tick;
}

TimerHandle_t xTimerCreateStatic(const char *name, TickType_t period, BaseType_t auto_reload, void *id,
                                 TimerCallbackFunction_t callback, StaticTimer_t *storage)
{
    (void)name;
    (void)id;
    CHECK(auto_reload == pdFALSE);
    storage->callback = callback;
    storage->period = period;
    storage->running = false;
    s_fake_timer = storage;
    return storage;
}

BaseType_t xTimerStop(TimerHandle_t timer, TickType_t wait)
{
    (void)wait;
    timer->running = false;
    return pdPASS;
}

BaseType_t xTimerReset(TimerHandle_t timer, TickType_t wait)
{
    (void)wait;
    timer->running = true;
    return pdPASS;
}

/* The SDK is called with the network lock held, but not the connection
 * lock. */
int wifi_mgmr_sta_connect(const wifi_mgmr_sta_connect_params_t *config)
{
    CHECK(config != NULL);
    CHECK(s_fake_locks_held == 1);
    s_fake_sta_connect_calls++;
    s_fake_sta_connect_params = *config;
    return s_fake_sta_connect_result;
}

int wifi_sta_disconnect(void)
{
    CHECK(s_fake_locks_held == 1);
    s_fake_sta_disconnect_calls++;
    return s_fake_sta_disconnect_result;
}

int fhost_wpa_remove_vif(int fhost_vif_idx)
{
    CHECK(fhost_vif_idx == 0);
    CHECK(s_fake_locks_held == 1);
    s_fake_remove_vif_calls++;
    return 0;
}

int wifi_mgmr_sta_autoconnect_enable(void)
{
    CHECK(s_fake_locks_held == 1);
    s_fake_autoconnect_enable_calls++;
    return s_fake_autoconnect_enable_result;
}

int wifi_mgmr_sta_autoconnect_disable(void)
{
    CHECK(s_fake_locks_held == 1);
    s_fake_autoconnect_disable_calls++;
    return s_fake_autoconnect_disable_result;
}

void apiservice_notify(const char *path)
{
    CHECK(s_fake_locks_held == 0);
    if (s_fake_notify_calls < FAKE_MAX_NOTIFY) {
        s_fake_notify_paths[s_fake_notify_calls] = path;
    }
    s_fake_notify_calls++;
}

static void fake_reset(void)
{
    s_fake_locks_held = 0;
    s_fake_tick = 0;
    s_fake_timer = NULL;
    s_fake_dhcp_timeout_calls = 0;
    s_fake_sta_connect_result = 0;
    s_fake_sta_connect_calls = 0;
    memset(&s_fake_sta_connect_params, 0, sizeof(s_fake_sta_connect_params));
    s_fake_sta_disconnect_result = 0;
    s_fake_sta_disconnect_calls = 0;
    s_fake_remove_vif_calls = 0;
    s_fake_autoconnect_enable_result = 0;
    s_fake_autoconnect_enable_calls = 0;
    s_fake_autoconnect_disable_result = 0;
    s_fake_autoconnect_disable_calls = 0;
    memset(s_fake_notify_paths, 0, sizeof(s_fake_notify_paths));
    s_fake_notify_calls = 0;
}

static bool notified(int index, const char *path)
{
    return index < s_fake_notify_calls && index < FAKE_MAX_NOTIFY &&
           strcmp(s_fake_notify_paths[index], path) == 0;
}

static uint8_t conn_state(void)
{
    uint8_t state = 0xff;
    CHECK(wifi_conn_get_state(&state) == 0);
    return state;
}

static uint8_t conn_fail_reason(void)
{
    uint8_t reason = 0xff;
    CHECK(wifi_conn_get_fail_reason(&reason) == 0);
    return reason;
}

/* The on_dhcp_timeout of wifi_conn_init(), which queues the timeout to the
 * WiFi event task in the firmware. */
static void fake_on_dhcp_timeout(void)
{
    s_fake_dhcp_timeout_calls++;
}

static void setup_runtime(void)
{
    fake_reset();
    wifi_conn_init(fake_on_dhcp_timeout);
    s_fake_tick = 1000;
}

/* Ready, with a network stored. */
static void setup_runtime_with_network(void)
{
    setup_runtime();
    CHECK(wifi_conn_set_ssid((const uint8_t *)"net", 3) == 0);
    CHECK(wifi_conn_set_password("password", 8) == 0);
    wifi_conn_set_ready();
}

/* Joined, with the state connecting. */
static void setup_runtime_connecting(void)
{
    setup_runtime_with_network();
    CHECK(wifi_conn_connect() == 0);
    s_fake_notify_calls = 0;
}

static wifi_conn_t s_conn;

static void init_with_network(void)
{
    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_ssid(&s_conn, (const uint8_t *)"net", 3) == 0);
    CHECK(wifi_conn_store_password(&s_conn, "password", 8) == 0);
}

/* wifi_conn_state_t is public in wifi.h. Its values are the protocol values
 * of wifi.state and must not change. */
static void test_state_values_are_the_protocol_values(void)
{
    CHECK(WIFI_CONN_STATE_DISCONNECTED == 0);
    CHECK(WIFI_CONN_STATE_CONNECTING == 1);
    CHECK(WIFI_CONN_STATE_CONNECTED == 2);
    CHECK(WIFI_CONN_STATE_GOT_IP == 3);
    CHECK(WIFI_CONN_STATE_FAILED == 4);
}

static void test_init_is_disconnected_without_network(void)
{
    wifi_conn_reset(&s_conn);
    CHECK(s_conn.state == WIFI_CONN_STATE_DISCONNECTED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
    CHECK(s_conn.ssid_len == 0);
    CHECK(wifi_conn_begin(&s_conn) == -ENOENT);
    CHECK(s_conn.state == WIFI_CONN_STATE_DISCONNECTED);
}

static void test_ssid_length(void)
{
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN + 1];
    memset(ssid, 'a', sizeof(ssid));

    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_ssid(&s_conn, ssid, 0) == -EINVAL);
    CHECK(wifi_conn_store_ssid(&s_conn, ssid, WIFI_CONN_SSID_MAX_LEN + 1) == -EINVAL);
    CHECK(wifi_conn_store_ssid(&s_conn, ssid, WIFI_CONN_SSID_MAX_LEN) == 0);
    CHECK(s_conn.ssid_len == WIFI_CONN_SSID_MAX_LEN);
}

static void test_ssid_is_bytes(void)
{
    const uint8_t ssid[] = { 0xff, 0x00, 'x' };

    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_ssid(&s_conn, ssid, sizeof(ssid)) == 0);
    CHECK(s_conn.ssid_len == sizeof(ssid));
    CHECK(memcmp(s_conn.ssid, ssid, sizeof(ssid)) == 0);
    /* A shorter SSID leaves no bytes of the longer one. */
    CHECK(wifi_conn_store_ssid(&s_conn, (const uint8_t *)"a", 1) == 0);
    CHECK(s_conn.ssid[1] == 0 && s_conn.ssid[2] == 0);
}

static void test_password_length(void)
{
    char password[WIFI_CONN_PASSWORD_MAX_LEN + 1];
    memset(password, 'p', sizeof(password));

    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_password(&s_conn, password, 1) == -EINVAL);
    CHECK(wifi_conn_store_password(&s_conn, password, WIFI_CONN_PASSWORD_MIN_LEN - 1) == -EINVAL);
    CHECK(wifi_conn_store_password(&s_conn, password, WIFI_CONN_PASSWORD_MAX_LEN + 1) == -EINVAL);
    CHECK(wifi_conn_store_password(&s_conn, password, WIFI_CONN_PASSWORD_MIN_LEN) == 0);
    CHECK(wifi_conn_store_password(&s_conn, password, WIFI_CONN_PASSWORD_MAX_LEN) == 0);
    CHECK(s_conn.password_len == WIFI_CONN_PASSWORD_MAX_LEN);
    CHECK(s_conn.password[WIFI_CONN_PASSWORD_MAX_LEN] == '\0');
    /* Open network */
    CHECK(wifi_conn_store_password(&s_conn, NULL, 0) == 0);
    CHECK(s_conn.password_len == 0);
    CHECK(s_conn.password[0] == '\0');
}

static void test_password_with_nul_is_refused(void)
{
    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_password(&s_conn, "pass\0word", 9) == -EINVAL);
}

static void test_successful_join(void)
{
    init_with_network();
    CHECK(wifi_conn_begin(&s_conn) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    CHECK(wifi_conn_on_connected(&s_conn, 100) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(wifi_conn_on_got_ip(&s_conn) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_GOT_IP);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
}

static void test_ap_not_found(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL) == STATE_AND_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_AP_NOT_FOUND);
}

static void test_wrong_password(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_CONNECTION) == STATE_AND_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_AUTH);
}

static void test_fail_reason_of(void)
{
    CHECK(wifi_conn_fail_reason_of(12, false) == WIFI_CONN_FAIL_AP_NOT_FOUND);
    CHECK(wifi_conn_fail_reason_of(7, false) == WIFI_CONN_FAIL_AUTH);
    CHECK(wifi_conn_fail_reason_of(7, true) == WIFI_CONN_FAIL_OTHER);
    CHECK(wifi_conn_fail_reason_of(2, false) == WIFI_CONN_FAIL_AUTH);
    CHECK(wifi_conn_fail_reason_of(8, true) == WIFI_CONN_FAIL_AUTH);
    CHECK(wifi_conn_fail_reason_of(17, false) == WIFI_CONN_FAIL_AUTH);
    CHECK(wifi_conn_fail_reason_of(16, true) == WIFI_CONN_FAIL_OTHER);
    CHECK(wifi_conn_fail_reason_of(0, false) == WIFI_CONN_FAIL_OTHER);
}

static void test_deauth_after_connected_is_other(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn, 0);
    wifi_conn_on_got_ip(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_CONNECTION);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_OTHER);
}

static void test_user_disconnect_is_not_a_failure(void)
{
    /* Joining another network: the old one is left with code 19. */
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn, 0);
    wifi_conn_on_got_ip(&s_conn);
    wifi_conn_begin(&s_conn);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH) == 0);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DISCONNECT_BY_USER_NO_DEAUTH) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
}

static void test_begin_resets_fail_reason(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL);
    CHECK(wifi_conn_begin(&s_conn) == STATE_AND_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
}

static void test_retries_stay_failed(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL);
    CHECK(wifi_conn_on_connecting(&s_conn) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_AP_NOT_FOUND);
    /* The same reason again changes nothing. */
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    /* A rejoin that succeeds leaves failed. */
    CHECK(wifi_conn_on_connected(&s_conn, 0u) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
}

static void test_end_disconnects_and_ignores_later_events(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn, 0);
    CHECK(wifi_conn_end(&s_conn) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_DISCONNECTED);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL) == 0);
    CHECK(wifi_conn_on_connected(&s_conn, 0) == 0);
    CHECK(wifi_conn_on_got_ip(&s_conn) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_DISCONNECTED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
    /* The network is kept for the next join. */
    CHECK(wifi_conn_begin(&s_conn) == WIFI_CONN_CHANGED_STATE);
}

static void test_end_keeps_fail_reason(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_CONNECTION);
    wifi_conn_end(&s_conn);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_AUTH);
}

static void test_dhcp_timeout(void)
{
    const uint32_t t0 = 0xfffff000u; /* wraps during the timeout */

    init_with_network();
    wifi_conn_begin(&s_conn);
    CHECK(wifi_conn_check_dhcp_timeout(&s_conn, t0 + WIFI_CONN_DHCP_TIMEOUT_MS) == 0);
    wifi_conn_on_connected(&s_conn, t0);
    CHECK(wifi_conn_check_dhcp_timeout(&s_conn, t0 + WIFI_CONN_DHCP_TIMEOUT_MS - 1) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(wifi_conn_check_dhcp_timeout(&s_conn, t0 + WIFI_CONN_DHCP_TIMEOUT_MS) == STATE_AND_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NO_IP);
    /* A late address clears the failure. */
    CHECK(wifi_conn_on_got_ip(&s_conn) == STATE_AND_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_GOT_IP);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
}

static void test_no_dhcp_timeout_with_ip(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn, 0);
    wifi_conn_on_got_ip(&s_conn);
    CHECK(wifi_conn_check_dhcp_timeout(&s_conn, WIFI_CONN_DHCP_TIMEOUT_MS * 2) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_GOT_IP);
}

static void test_lost_ip_restarts_dhcp_timeout(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn, 0);
    wifi_conn_on_got_ip(&s_conn);
    CHECK(wifi_conn_on_lost_ip(&s_conn, 50000) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(wifi_conn_check_dhcp_timeout(&s_conn, 50000 + WIFI_CONN_DHCP_TIMEOUT_MS - 1) == 0);
    CHECK(wifi_conn_check_dhcp_timeout(&s_conn, 50000 + WIFI_CONN_DHCP_TIMEOUT_MS) == STATE_AND_REASON);
}

static void test_runtime_init_is_disconnected(void)
{
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];
    size_t len = 0xff;

    setup_runtime();
    CHECK(conn_state() == WIFI_CONN_STATE_DISCONNECTED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_NONE);
    CHECK(wifi_conn_get_ssid(ssid, sizeof(ssid), &len) == 0);
    CHECK(len == 0);
    CHECK(s_fake_timer != NULL);
    CHECK(s_fake_timer->period == pdMS_TO_TICKS(WIFI_CONN_DHCP_TIMEOUT_MS));
    CHECK(!s_fake_timer->running);
    CHECK(s_fake_notify_calls == 0);
}

static void test_runtime_set_and_get_ssid(void)
{
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];
    size_t len = 0;

    setup_runtime();
    CHECK(wifi_conn_set_ssid((const uint8_t *)"net", 0) == -EINVAL);
    CHECK(wifi_conn_set_ssid((const uint8_t *)"my-net", 6) == 0);
    CHECK(wifi_conn_get_ssid(ssid, sizeof(ssid), &len) == 0);
    CHECK(len == 6 && memcmp(ssid, "my-net", 6) == 0);
    CHECK(wifi_conn_get_ssid(ssid, WIFI_CONN_SSID_MAX_LEN - 1, &len) == -EINVAL);
    CHECK(wifi_conn_set_password("short", 5) == -EINVAL);
}

static void test_runtime_connect_before_ready(void)
{
    setup_runtime();
    CHECK(wifi_conn_set_ssid((const uint8_t *)"net", 3) == 0);
    CHECK(wifi_conn_connect() == -EAGAIN);
    CHECK(s_fake_sta_connect_calls == 0);
    CHECK(s_fake_notify_calls == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_DISCONNECTED);
}

static void test_runtime_connect_without_ssid(void)
{
    setup_runtime();
    wifi_conn_set_ready();
    CHECK(wifi_conn_connect() == -ENOENT);
    CHECK(s_fake_sta_connect_calls == 0);
    CHECK(s_fake_notify_calls == 0);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_connect_flow(void)
{
    setup_runtime_with_network();
    CHECK(wifi_conn_connect() == 0);
    CHECK(s_fake_sta_connect_calls == 1);
    CHECK(s_fake_sta_connect_params.ssid_len == 3);
    CHECK(memcmp(s_fake_sta_connect_params.ssid, "net", 3) == 0);
    CHECK(s_fake_sta_connect_params.key_len == 8);
    CHECK(memcmp(s_fake_sta_connect_params.key, "password", 8) == 0);
    CHECK(s_fake_sta_connect_params.use_dhcp == 1);
    CHECK(s_fake_sta_connect_params.scan_mode == 1);
    CHECK(s_fake_autoconnect_enable_calls == 1);
    /* Nothing to leave on the first join. */
    CHECK(s_fake_sta_disconnect_calls == 0);
    CHECK(s_fake_notify_calls == 1 && notified(0, "wifi.state"));
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);

    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTING, 0);
    CHECK(s_fake_notify_calls == 1);
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_timer->running);
    CHECK(s_fake_notify_calls == 2);
    wifi_conn_handle_event(CODE_WIFI_ON_GOT_IP, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_GOT_IP);
    CHECK(!s_fake_timer->running);
    CHECK(s_fake_notify_calls == 3);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_connect_while_active_leaves_first(void)
{
    setup_runtime_connecting();
    CHECK(wifi_conn_connect() == 0);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(s_fake_remove_vif_calls == 0);
    CHECK(s_fake_sta_connect_calls == 2);

    /* Not connected yet: the running join is stopped instead. */
    s_fake_sta_disconnect_result = -1;
    CHECK(wifi_conn_connect() == 0);
    CHECK(s_fake_sta_disconnect_calls == 2);
    CHECK(s_fake_remove_vif_calls == 1);
}

static void test_runtime_connect_rejected_by_sdk(void)
{
    setup_runtime_with_network();
    s_fake_sta_connect_result = -1;
    CHECK(wifi_conn_connect() == -EIO);
    CHECK(s_fake_autoconnect_enable_calls == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_DISCONNECTED);
    CHECK(s_fake_locks_held == 0);

    /* Later events of the refused join are ignored. */
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_DISCONNECTED);
}

static void test_runtime_autoconnect_rejected_by_sdk(void)
{
    setup_runtime_with_network();
    s_fake_autoconnect_enable_result = -1;
    CHECK(wifi_conn_connect() == -EIO);
    CHECK(s_fake_sta_connect_calls == 1);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(conn_state() == WIFI_CONN_STATE_DISCONNECTED);
}

static void test_runtime_disconnect(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    s_fake_notify_calls = 0;
    CHECK(wifi_conn_disconnect() == 0);
    CHECK(s_fake_autoconnect_disable_calls == 1);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(!s_fake_timer->running);
    CHECK(conn_state() == WIFI_CONN_STATE_DISCONNECTED);
    CHECK(s_fake_notify_calls == 1 && notified(0, "wifi.state"));

    /* Not active: autoconnect is disabled, but there is nothing to leave. */
    CHECK(wifi_conn_disconnect() == 0);
    CHECK(s_fake_autoconnect_disable_calls == 2);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(s_fake_notify_calls == 1);
}

static void test_runtime_disconnect_before_ready(void)
{
    setup_runtime();
    CHECK(wifi_conn_disconnect() == 0);
    CHECK(s_fake_autoconnect_disable_calls == 0);
    CHECK(s_fake_sta_disconnect_calls == 0);
}

static void test_runtime_disconnect_rejected_by_sdk(void)
{
    setup_runtime_connecting();
    s_fake_autoconnect_disable_result = -1;
    CHECK(wifi_conn_disconnect() == -EIO);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(conn_state() == WIFI_CONN_STATE_DISCONNECTED);
}

static void test_runtime_failed_join_notifies_reason_first(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_AUTHENTICATION_FAILURE);
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_AUTH);
    CHECK(s_fake_notify_calls == 2);
    CHECK(notified(0, "wifi.fail_reason"));
    CHECK(notified(1, "wifi.state"));
}

static void test_runtime_dhcp_timeout(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(s_fake_timer->running);
    s_fake_notify_calls = 0;

    /* Handled early, for example after a stale timer: no change. */
    s_fake_tick += WIFI_CONN_DHCP_TIMEOUT_MS - 1;
    wifi_conn_handle_dhcp_timeout();
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_notify_calls == 0);

    s_fake_tick += 1;
    wifi_conn_handle_dhcp_timeout();
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_NO_IP);
    CHECK(s_fake_notify_calls == 2);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_lost_ip_restarts_dhcp_timer(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    wifi_conn_handle_event(CODE_WIFI_ON_GOT_IP, 0);
    CHECK(!s_fake_timer->running);
    s_fake_tick += 5000;
    wifi_conn_handle_event(CODE_WIFI_ON_LOST_IP, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_timer->running);

    s_fake_tick += WIFI_CONN_DHCP_TIMEOUT_MS - 1;
    wifi_conn_handle_dhcp_timeout();
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
}

/* The timer runs in the timer task, so it only hands the timeout over. */
static void test_runtime_dhcp_timer_only_hands_over(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    s_fake_notify_calls = 0;
    s_fake_tick += WIFI_CONN_DHCP_TIMEOUT_MS;

    s_fake_timer->callback(s_fake_timer);
    CHECK(s_fake_dhcp_timeout_calls == 1);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_notify_calls == 0);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_other_event_is_ignored(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_SCAN_DONE, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);
    CHECK(s_fake_notify_calls == 0);
}

static void test_runtime_get_rejects_null(void)
{
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];
    size_t len;

    setup_runtime();
    CHECK(wifi_conn_get_state(NULL) == -EINVAL);
    CHECK(wifi_conn_get_fail_reason(NULL) == -EINVAL);
    CHECK(wifi_conn_get_ssid(NULL, sizeof(ssid), &len) == -EINVAL);
    CHECK(wifi_conn_get_ssid(ssid, sizeof(ssid), NULL) == -EINVAL);
}

int main(void)
{
    test_state_values_are_the_protocol_values();
    test_init_is_disconnected_without_network();
    test_ssid_length();
    test_ssid_is_bytes();
    test_password_length();
    test_password_with_nul_is_refused();
    test_successful_join();
    test_ap_not_found();
    test_wrong_password();
    test_fail_reason_of();
    test_deauth_after_connected_is_other();
    test_user_disconnect_is_not_a_failure();
    test_begin_resets_fail_reason();
    test_retries_stay_failed();
    test_end_disconnects_and_ignores_later_events();
    test_end_keeps_fail_reason();
    test_dhcp_timeout();
    test_no_dhcp_timeout_with_ip();
    test_lost_ip_restarts_dhcp_timeout();
    test_runtime_init_is_disconnected();
    test_runtime_set_and_get_ssid();
    test_runtime_connect_before_ready();
    test_runtime_connect_without_ssid();
    test_runtime_connect_flow();
    test_runtime_connect_while_active_leaves_first();
    test_runtime_connect_rejected_by_sdk();
    test_runtime_autoconnect_rejected_by_sdk();
    test_runtime_disconnect();
    test_runtime_disconnect_before_ready();
    test_runtime_disconnect_rejected_by_sdk();
    test_runtime_failed_join_notifies_reason_first();
    test_runtime_dhcp_timeout();
    test_runtime_dhcp_timer_only_hands_over();
    test_runtime_lost_ip_restarts_dhcp_timer();
    test_runtime_other_event_is_ignored();
    test_runtime_get_rejects_null();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("wifi conn tests passed\n");
    return EXIT_SUCCESS;
}

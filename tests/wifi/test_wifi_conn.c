#include "wifi_conn.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "wifi_mgmr_ext.h"
#include "fhost_wpa.h"

#include "apiservice.h"
#include "network.h"
#include "wifi_internal.h"

static int s_failures;

#define CHECK(cond_)                                                       \
    do {                                                                   \
        if (!(cond_)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond_);        \
            s_failures++;                                                  \
        }                                                                  \
    } while (0)

#define STATE_AND_REASON (WIFI_CONN_CHANGED_STATE | WIFI_CONN_CHANGED_FAIL_REASON)

/* Only its address is used. */
struct netif {
    int id;
};


/* Fakes of the SDK, FreeRTOS, the API Service, the network module and wifi.c,
 * set up and inspected by the tests of the connection runtime. */

#define FAKE_MAX_NOTIFY 16
#define FAKE_KEY_SIZE 80

static int s_fake_locks_held;
static int s_fake_sta_connect_result;
static int s_fake_sta_connect_calls;
static wifi_mgmr_sta_connect_params_t s_fake_sta_connect_params;
static int s_fake_sta_disconnect_result;
static int s_fake_sta_disconnect_calls;
static int s_fake_remove_vif_calls;
static int s_fake_keepalive_s;
static int s_fake_autoconnect_enable_result;
static int s_fake_autoconnect_enable_calls;
static int s_fake_autoconnect_disable_result;
static int s_fake_autoconnect_disable_calls;
static int s_fake_ap_start_result;
static int s_fake_ap_start_calls;
static char s_fake_ap_ssid[WIFI_CONN_SSID_MAX_LEN + 1];
static char s_fake_ap_key[FAKE_KEY_SIZE];
static bool s_fake_ap_key_null;
static char s_fake_ap_akm[FAKE_KEY_SIZE];
static bool s_fake_ap_akm_null;
static uint8_t s_fake_ap_channel;
static bool s_fake_ap_use_dhcpd;
static int s_fake_ap_stop_result;
static int s_fake_ap_stop_calls;
static const char *s_fake_notify_paths[FAKE_MAX_NOTIFY];
static int s_fake_notify_calls;
static int32_t s_fake_prepare_result;
static int s_fake_prepare_calls;
static network_link_t s_fake_prepare_link;
static int s_fake_link_up_calls;
static struct netif *s_fake_link_up_netif;
static int s_fake_link_down_calls;
static char s_fake_country[3];
static int s_fake_set_country_result;
static int s_fake_set_country_calls;
static char s_fake_country_at_start[3];
static struct netif s_fake_netifs[WIFI_MODE_COUNT];
static TickType_t s_fake_tick;
static int32_t s_fake_silence_result;
static uint32_t s_fake_silent_ms;
static int s_fake_probe_calls;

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

/* The answer of the AP arrives while the deck waits for it. */
static bool s_fake_reject_in_delay;
static int s_fake_delay_calls;

void vTaskDelay(TickType_t ticks)
{
    (void)ticks;
    s_fake_delay_calls++;
    if (s_fake_reject_in_delay) {
        wifi_conn_password_rejected();
    }
}

TickType_t xTaskGetTickCount(void)
{
    return s_fake_tick;
}

/* The SDK and the network module are called with the network lock held, but
 * not the connection lock. */
int wifi_mgmr_sta_connect(const wifi_mgmr_sta_connect_params_t *config)
{
    CHECK(config != NULL);
    CHECK(s_fake_locks_held == 1);
    s_fake_sta_connect_calls++;
    s_fake_sta_connect_params = *config;
    memcpy(s_fake_country_at_start, s_fake_country, sizeof(s_fake_country_at_start));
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

int wifi_mgmr_sta_keepalive_time_set(uint8_t time_seconds)
{
    CHECK(s_fake_locks_held == 1);
    s_fake_keepalive_s = time_seconds;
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

static void copy_string(char *dst, size_t size, const char *src, bool *was_null)
{
    *was_null = src == NULL;
    memset(dst, 0, size);
    if (src != NULL) {
        CHECK(strlen(src) < size);
        strncpy(dst, src, size - 1);
    }
}

int wifi_mgmr_ap_start(const wifi_mgmr_ap_params_t *config)
{
    bool ssid_null;

    CHECK(config != NULL);
    CHECK(s_fake_locks_held == 1);
    s_fake_ap_start_calls++;
    memcpy(s_fake_country_at_start, s_fake_country, sizeof(s_fake_country_at_start));
    copy_string(s_fake_ap_ssid, sizeof(s_fake_ap_ssid), config->ssid, &ssid_null);
    CHECK(!ssid_null);
    copy_string(s_fake_ap_key, sizeof(s_fake_ap_key), config->key, &s_fake_ap_key_null);
    copy_string(s_fake_ap_akm, sizeof(s_fake_ap_akm), config->akm, &s_fake_ap_akm_null);
    s_fake_ap_channel = config->channel;
    s_fake_ap_use_dhcpd = config->use_dhcpd;
    return s_fake_ap_start_result;
}

int wifi_mgmr_ap_stop(void)
{
    CHECK(s_fake_locks_held == 1);
    s_fake_ap_stop_calls++;
    return s_fake_ap_stop_result;
}

void apiservice_notify(const char *path)
{
    CHECK(s_fake_locks_held == 0);
    if (s_fake_notify_calls < FAKE_MAX_NOTIFY) {
        s_fake_notify_paths[s_fake_notify_calls] = path;
    }
    s_fake_notify_calls++;
}

int32_t network_prepare(network_link_t link, const char **why)
{
    CHECK(s_fake_locks_held == 1);
    CHECK(why != NULL);
    s_fake_prepare_calls++;
    s_fake_prepare_link = link;
    if (s_fake_prepare_result != 0) {
        *why = "network says no";
    }
    return s_fake_prepare_result;
}

void network_set_link_up(struct netif *netif)
{
    CHECK(s_fake_locks_held == 1);
    s_fake_link_up_calls++;
    s_fake_link_up_netif = netif;
}

void network_set_link_down(void)
{
    CHECK(s_fake_locks_held == 1);
    s_fake_link_down_calls++;
}

struct netif *wifi_get_netif(uint8_t mode)
{
    CHECK(mode < WIFI_MODE_COUNT);
    return &s_fake_netifs[mode];
}

int32_t wifi_get_ap_silence(uint32_t *silent_ms)
{
    *silent_ms = s_fake_silent_ms;
    return s_fake_silence_result;
}

/* Takes the lwIP lock, so not called with the connection lock held. */
void wifi_send_probe(void)
{
    CHECK(s_fake_locks_held == 1);
    s_fake_probe_calls++;
}

/* The SDK stores the code it is given, NUL-terminated in 3 bytes. */
int wifi_mgmr_set_country_code(char *country_code)
{
    CHECK(country_code != NULL);
    CHECK(s_fake_locks_held == 1);
    s_fake_set_country_calls++;
    if (s_fake_set_country_result == 0) {
        CHECK(strlen(country_code) == 2);
        memcpy(s_fake_country, country_code, sizeof(s_fake_country));
    }
    return s_fake_set_country_result;
}

int wifi_mgmr_get_country_code(char *country_code)
{
    CHECK(country_code != NULL);
    memcpy(country_code, s_fake_country, sizeof(s_fake_country));
    return 0;
}

static void fake_reset(void)
{
    s_fake_locks_held = 0;
    s_fake_reject_in_delay = false;
    s_fake_delay_calls = 0;
    s_fake_sta_connect_result = 0;
    s_fake_sta_connect_calls = 0;
    memset(&s_fake_sta_connect_params, 0, sizeof(s_fake_sta_connect_params));
    s_fake_sta_disconnect_result = 0;
    s_fake_sta_disconnect_calls = 0;
    s_fake_remove_vif_calls = 0;
    s_fake_keepalive_s = 0;
    s_fake_autoconnect_enable_result = 0;
    s_fake_autoconnect_enable_calls = 0;
    s_fake_autoconnect_disable_result = 0;
    s_fake_autoconnect_disable_calls = 0;
    s_fake_ap_start_result = 0;
    s_fake_ap_start_calls = 0;
    memset(s_fake_ap_ssid, 0, sizeof(s_fake_ap_ssid));
    memset(s_fake_ap_key, 0, sizeof(s_fake_ap_key));
    s_fake_ap_key_null = false;
    memset(s_fake_ap_akm, 0, sizeof(s_fake_ap_akm));
    s_fake_ap_akm_null = false;
    s_fake_ap_channel = 0;
    s_fake_ap_use_dhcpd = true;
    s_fake_ap_stop_result = 0;
    s_fake_ap_stop_calls = 0;
    memset(s_fake_notify_paths, 0, sizeof(s_fake_notify_paths));
    s_fake_notify_calls = 0;
    s_fake_prepare_result = 0;
    s_fake_prepare_calls = 0;
    s_fake_prepare_link = (network_link_t)0xff;
    s_fake_link_up_calls = 0;
    s_fake_link_up_netif = NULL;
    s_fake_link_down_calls = 0;
    /* The SDK starts with the country of the board */
    memcpy(s_fake_country, "US", sizeof(s_fake_country));
    s_fake_set_country_result = 0;
    s_fake_set_country_calls = 0;
    memset(s_fake_country_at_start, 0, sizeof(s_fake_country_at_start));
    s_fake_tick = 0;
    s_fake_silence_result = 0;
    s_fake_silent_ms = 0;
    s_fake_probe_calls = 0;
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

static uint8_t conn_ap_clients(void)
{
    uint8_t count = 0xff;
    CHECK(wifi_conn_get_ap_clients(&count) == 0);
    return count;
}

static void setup_runtime(void)
{
    fake_reset();
    wifi_conn_init();
}

/* Ready, with a network stored, in station mode. */
static void setup_runtime_with_network(void)
{
    setup_runtime();
    CHECK(wifi_conn_set_ssid((const uint8_t *)"net", 3) == 0);
    CHECK(wifi_conn_set_password("password", 8) == 0);
    wifi_conn_set_ready();
}

/* A station join started, with the state connecting. */
static void setup_runtime_connecting(void)
{
    setup_runtime_with_network();
    CHECK(wifi_conn_connect(NULL) == 0);
    s_fake_notify_calls = 0;
}

/* An AP start asked for, on channel 11, with the state connecting. */
static void setup_runtime_ap_starting(void)
{
    setup_runtime_with_network();
    CHECK(wifi_conn_set_mode(WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_set_ap_channel(11) == 0);
    CHECK(wifi_conn_connect(NULL) == 0);
    s_fake_notify_calls = 0;
}

/* The AP running. */
static void setup_runtime_ap_started(void)
{
    setup_runtime_ap_starting();
    wifi_conn_handle_event(CODE_WIFI_ON_AP_STARTED, 0);
    s_fake_notify_calls = 0;
}


/* The connection struct, without the runtime. */

static wifi_conn_t s_conn;

static void init_with_network(void)
{
    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_ssid(&s_conn, (const uint8_t *)"net", 3) == 0);
    CHECK(wifi_conn_store_password(&s_conn, "password", 8) == 0);
}

static void init_ap(void)
{
    init_with_network();
    CHECK(wifi_conn_store_mode(&s_conn, WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_begin(&s_conn) == WIFI_CONN_CHANGED_STATE);
}

/* The enum values are the protocol values of wifi.state, wifi.mode and
 * wifi.fail_reason and must not change. */
static void test_values_are_the_protocol_values(void)
{
    CHECK(WIFI_CONN_STATE_IDLE == 0);
    CHECK(WIFI_CONN_STATE_CONNECTING == 1);
    CHECK(WIFI_CONN_STATE_CONNECTED == 2);
    CHECK(WIFI_CONN_STATE_FAILED == 3);
    CHECK(WIFI_MODE_STATION == 0);
    CHECK(WIFI_MODE_AP == 1);
    CHECK(WIFI_CONN_FAIL_NONE == 0);
    CHECK(WIFI_CONN_FAIL_NOT_FOUND == 1);
    CHECK(WIFI_CONN_FAIL_AUTH == 2);
    CHECK(WIFI_CONN_FAIL_AP_START == 3);
    CHECK(WIFI_CONN_FAIL_OTHER == 4);
    CHECK(WIFI_CONN_FAIL_LOST == 5);
}

static void test_reset_gives_the_defaults(void)
{
    wifi_conn_reset(&s_conn);
    CHECK(s_conn.state == WIFI_CONN_STATE_IDLE);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
    CHECK(s_conn.mode == WIFI_MODE_STATION);
    CHECK(s_conn.ap_channel == WIFI_CONN_AP_CHANNEL_DEFAULT);
    CHECK(strcmp(s_conn.country, "WW") == 0);
    CHECK(s_conn.ssid_len == 0);
    CHECK(s_conn.password_len == 0);
    CHECK(wifi_conn_begin(&s_conn) == -ENOENT);
    CHECK(s_conn.state == WIFI_CONN_STATE_IDLE);
}

static void test_ssid_length(void)
{
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN + 1];
    memset(ssid, 'a', sizeof(ssid));

    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_ssid(&s_conn, ssid, WIFI_CONN_SSID_MAX_LEN + 1) == -EINVAL);
    CHECK(wifi_conn_store_ssid(&s_conn, ssid, WIFI_CONN_SSID_MAX_LEN) == 0);
    CHECK(s_conn.ssid_len == WIFI_CONN_SSID_MAX_LEN);
    /* An empty SSID clears it. */
    CHECK(wifi_conn_store_ssid(&s_conn, NULL, 0) == 0);
    CHECK(s_conn.ssid_len == 0);
    CHECK(s_conn.ssid[0] == 0);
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

static void test_password_is_printable_ascii(void)
{
    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_password(&s_conn, " !~secret", 9) == 0);
    CHECK(wifi_conn_store_password(&s_conn, "pass\tword", 9) == -EINVAL);
    CHECK(wifi_conn_store_password(&s_conn, "pass\x7fword", 9) == -EINVAL);
    /* "lösenord" in UTF-8 */
    CHECK(wifi_conn_store_password(&s_conn, "l\xc3\xb6senord", 9) == -EINVAL);
    CHECK(s_conn.password_len == 9);
    CHECK(memcmp(s_conn.password, " !~secret", 9) == 0);
}

static void test_mode(void)
{
    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_mode(&s_conn, WIFI_MODE_AP) == 0);
    CHECK(s_conn.mode == WIFI_MODE_AP);
    CHECK(wifi_conn_store_mode(&s_conn, WIFI_MODE_COUNT) == -EINVAL);
    CHECK(s_conn.mode == WIFI_MODE_AP);
    CHECK(wifi_conn_store_mode(&s_conn, WIFI_MODE_STATION) == 0);
    CHECK(s_conn.mode == WIFI_MODE_STATION);
}

static void test_ap_channel(void)
{
    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_ap_channel(&s_conn, 0) == -EINVAL);
    CHECK(wifi_conn_store_ap_channel(&s_conn, WIFI_CONN_AP_CHANNEL_MAX + 1) == -EINVAL);
    CHECK(s_conn.ap_channel == WIFI_CONN_AP_CHANNEL_DEFAULT);
    CHECK(wifi_conn_store_ap_channel(&s_conn, WIFI_CONN_AP_CHANNEL_MIN) == 0);
    CHECK(wifi_conn_store_ap_channel(&s_conn, WIFI_CONN_AP_CHANNEL_MAX) == 0);
    CHECK(s_conn.ap_channel == WIFI_CONN_AP_CHANNEL_MAX);
}

static void test_country(void)
{
    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_store_country(&s_conn, "NO", 2) == -EINVAL);
    CHECK(wifi_conn_store_country(&s_conn, "se", 2) == -EINVAL);
    CHECK(wifi_conn_store_country(&s_conn, "SE", 1) == -EINVAL);
    CHECK(wifi_conn_store_country(&s_conn, "SEE", 3) == -EINVAL);
    CHECK(wifi_conn_store_country(&s_conn, NULL, 0) == -EINVAL);
    CHECK(strcmp(s_conn.country, "WW") == 0);
    /* Not NUL-terminated: only the two bytes are read */
    CHECK(wifi_conn_store_country(&s_conn, "JPx", 2) == 0);
    CHECK(strcmp(s_conn.country, "JP") == 0);
    CHECK(wifi_conn_store_country(&s_conn, "SE", 2) == 0);
    CHECK(strcmp(s_conn.country, "SE") == 0);
}

static void test_check(void)
{
    const uint8_t ssid_with_nul[] = { 'a', 0x00, 'b' };
    const char *why = NULL;

    wifi_conn_reset(&s_conn);
    CHECK(wifi_conn_check(&s_conn, &why) == -ENOENT);
    CHECK(why != NULL && strcmp(why, "no SSID set") == 0);

    init_with_network();
    why = NULL;
    CHECK(wifi_conn_check(&s_conn, &why) == 0);
    CHECK(why == NULL);

    /* A station joins whatever channel the AP uses, and takes any SSID. */
    CHECK(wifi_conn_store_ap_channel(&s_conn, 13) == 0);
    CHECK(wifi_conn_store_ssid(&s_conn, ssid_with_nul, sizeof(ssid_with_nul)) == 0);
    CHECK(wifi_conn_check(&s_conn, &why) == 0);

    /* An AP needs a channel of the country, and an SSID without NUL. */
    CHECK(wifi_conn_store_mode(&s_conn, WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_store_country(&s_conn, "SE", 2) == 0);
    CHECK(wifi_conn_check(&s_conn, &why) == -EINVAL);
    CHECK(why != NULL && strstr(why, "AP SSID") != NULL);
    CHECK(wifi_conn_store_ssid(&s_conn, (const uint8_t *)"net", 3) == 0);
    CHECK(wifi_conn_check(&s_conn, &why) == 0);
    why = NULL;
    CHECK(wifi_conn_store_country(&s_conn, "WW", 2) == 0);
    CHECK(wifi_conn_check(&s_conn, &why) == -EINVAL);
    CHECK(why != NULL && strstr(why, "channel") != NULL);
    CHECK(wifi_conn_store_country(&s_conn, "US", 2) == 0);
    CHECK(wifi_conn_check(&s_conn, &why) == -EINVAL);
    CHECK(wifi_conn_store_ap_channel(&s_conn, 11) == 0);
    CHECK(wifi_conn_check(&s_conn, &why) == 0);
}

static void test_successful_join(void)
{
    init_with_network();
    CHECK(wifi_conn_begin(&s_conn) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    CHECK(s_conn.running_mode == WIFI_MODE_STATION);
    CHECK(wifi_conn_on_connected(&s_conn) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
}

static void test_ap_not_found(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL) == STATE_AND_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NOT_FOUND);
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
    CHECK(wifi_conn_fail_reason_of(12, false) == WIFI_CONN_FAIL_NOT_FOUND);
    CHECK(wifi_conn_fail_reason_of(7, false) == WIFI_CONN_FAIL_AUTH);
    CHECK(wifi_conn_fail_reason_of(7, true) == WIFI_CONN_FAIL_LOST);
    CHECK(wifi_conn_fail_reason_of(2, false) == WIFI_CONN_FAIL_AUTH);
    CHECK(wifi_conn_fail_reason_of(8, false) == WIFI_CONN_FAIL_AUTH);
    CHECK(wifi_conn_fail_reason_of(8, true) == WIFI_CONN_FAIL_LOST);
    CHECK(wifi_conn_fail_reason_of(17, false) == WIFI_CONN_FAIL_AUTH);
    CHECK(wifi_conn_fail_reason_of(16, true) == WIFI_CONN_FAIL_LOST);
    CHECK(wifi_conn_fail_reason_of(19, true) == WIFI_CONN_FAIL_LOST);
    CHECK(wifi_conn_fail_reason_of(0, false) == WIFI_CONN_FAIL_OTHER);
    CHECK(wifi_conn_fail_reason_of(16, false) == WIFI_CONN_FAIL_OTHER);
}

static void test_deauth_after_connected_is_lost(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_CONNECTION);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_LOST);
}

static void test_user_disconnect_is_not_a_failure(void)
{
    /* Joining another network: the old one is left with code 19. */
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn);
    wifi_conn_begin(&s_conn);
    wifi_conn_expect_sta_leave(&s_conn);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);

    /* Only the first disconnect is the leave. */
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DISCONNECT_BY_USER_NO_DEAUTH);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
}

static void test_leave_during_a_join_is_not_a_failure(void)
{
    /* A join that is stopped ends with the code of the step it was at. */
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_begin(&s_conn);
    wifi_conn_expect_sta_leave(&s_conn);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_4WAY_HANDSHAKE_PSK_TIMEOUT) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
}

static void test_stack_disconnect_is_a_failure(void)
{
    /* The WiFi stack also leaves with code 19, e.g. after an SA Query with
     * no answer from an AP that restarted. */
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_LOST);
}

static void test_leave_is_forgotten_when_a_join_starts(void)
{
    /* A leave with no disconnect event: the next join clears it. */
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_expect_sta_leave(&s_conn);
    wifi_conn_on_connecting(&s_conn);
    wifi_conn_on_connected(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_LOST);
}

static void test_leave_is_forgotten_when_a_join_is_done(void)
{
    /* A leave while the SDK is between two of its own joins gives no
     * disconnect, and the SDK posts no CONNECTING: the join that is done
     * clears it, so that the next loss is reported. */
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH);
    wifi_conn_expect_sta_leave(&s_conn);
    wifi_conn_begin(&s_conn);
    CHECK(wifi_conn_on_connected(&s_conn) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH) != 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_LOST);
}

/* Joined, and the first check done at now_ms with the AP heard. */
static void init_watched(uint32_t now_ms)
{
    bool probe = true;

    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 0, now_ms, &probe) == 0);
    CHECK(!probe);
}

static void test_silent_ap_is_probed_then_lost(void)
{
    bool probe = true;

    init_watched(1000);
    CHECK(wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_PROBE_MS - 1, 10000, &probe) == 0);
    CHECK(!probe);
    CHECK(wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_PROBE_MS, 10001, &probe) == 0);
    CHECK(probe);
    CHECK(wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_LOST_MS - 1, 11000, &probe) == 0);
    CHECK(probe);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_LOST_MS, 11001, &probe) == STATE_AND_REASON);
    CHECK(!probe);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_LOST);
    /* Still silent: nothing more, until the SDK gives up as well. */
    CHECK(wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_LOST_MS + 500, 11501, &probe) == 0);
    CHECK(!probe);
    CHECK(wifi_conn_on_disconnect(&s_conn, 16) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_LOST);
}

static void test_silence_before_the_join_does_not_count(void)
{
    bool probe;

    /* Across a wrap of the clock */
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 900000, UINT32_MAX - 99, &probe) == 0);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 900000, WIFI_CONN_LOST_MS - 101, &probe) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 900000, WIFI_CONN_LOST_MS - 100, &probe) == STATE_AND_REASON);
}

static void test_ap_heard_again_is_connected_after_a_while(void)
{
    bool probe;

    init_watched(0);
    wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_LOST_MS, 10000, &probe);
    CHECK(wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_HEARD_MS, 10500, &probe) == 0);
    CHECK(!probe);
    /* Heard, then silent: the wait starts over. */
    CHECK(wifi_conn_on_ap_silence(&s_conn, 100, 11000, &probe) == 0);
    CHECK(probe);
    CHECK(wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_HEARD_MS, 12500, &probe) == 0);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 100, 13000, &probe) == 0);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 100, 13000 + WIFI_CONN_RECOVERED_MS - 1, &probe) == 0);
    CHECK(probe);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 100, 13000 + WIFI_CONN_RECOVERED_MS, &probe) == STATE_AND_REASON);
    CHECK(!probe);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);

    /* And lost again. */
    CHECK(wifi_conn_on_ap_silence(&s_conn, 100, 16000, &probe) == 0);
    CHECK(wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_LOST_MS, 20000, &probe) == STATE_AND_REASON);
}

/* An AP that restarted is heard again, but has forgotten the deck: the SDK
 * leaves during the wait, and the link never shows as connected. */
static void test_restarted_ap_stays_failed_until_the_rejoin(void)
{
    bool probe;

    init_watched(0);
    wifi_conn_on_ap_silence(&s_conn, WIFI_CONN_LOST_MS, 10000, &probe);
    wifi_conn_on_ap_silence(&s_conn, 100, 11000, &probe);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH) == 0);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 100, 20000, &probe) == 0);
    CHECK(!probe);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(wifi_conn_on_connecting(&s_conn) == 0);
    CHECK(wifi_conn_on_connected(&s_conn) == STATE_AND_REASON);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 10000, 30000, &probe) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
}

static void test_silence_is_ignored_when_not_joined(void)
{
    bool probe = true;

    init_with_network();
    CHECK(wifi_conn_on_ap_silence(&s_conn, 60000, 0, &probe) == 0);
    wifi_conn_begin(&s_conn);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 60000, 0, &probe) == 0);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 60000, 60000, &probe) == 0);
    CHECK(!probe);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);

    init_ap();
    wifi_conn_on_ap_started(&s_conn);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 60000, 0, &probe) == 0);
    CHECK(wifi_conn_on_ap_silence(&s_conn, 60000, 60000, &probe) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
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
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NOT_FOUND);
    /* The same reason again changes nothing. */
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    /* Another reason changes only the reason. */
    CHECK(wifi_conn_on_connecting(&s_conn) == 0);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_AUTHENTICATION_FAILURE) ==
          WIFI_CONN_CHANGED_FAIL_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
}

static void test_join_after_failure_clears_it(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL);
    wifi_conn_on_connecting(&s_conn);
    CHECK(wifi_conn_on_connected(&s_conn) == STATE_AND_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
}

static void test_end_idles_and_ignores_later_events(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_connected(&s_conn);
    CHECK(wifi_conn_end(&s_conn) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_IDLE);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL) == 0);
    CHECK(wifi_conn_on_connected(&s_conn) == 0);
    CHECK(wifi_conn_on_ap_started(&s_conn) == 0);
    CHECK(wifi_conn_on_ap_station_joined(&s_conn) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_IDLE);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
    CHECK(s_conn.ap_clients == 0);
    /* The settings are kept for the next start. */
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

static void test_begin_applies_mode_and_channel(void)
{
    init_with_network();
    CHECK(wifi_conn_store_mode(&s_conn, WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_store_ap_channel(&s_conn, 3) == 0);
    wifi_conn_begin(&s_conn);
    /* A SET after the start changes only the stored settings. */
    CHECK(wifi_conn_store_mode(&s_conn, WIFI_MODE_STATION) == 0);
    CHECK(wifi_conn_store_ap_channel(&s_conn, 9) == 0);
    CHECK(s_conn.running_mode == WIFI_MODE_AP);
    CHECK(s_conn.running_channel == 3);
}

static void test_ap_start(void)
{
    init_ap();
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    /* Station events do not apply to an AP. */
    CHECK(wifi_conn_on_connected(&s_conn) == 0);
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    CHECK(wifi_conn_on_ap_started(&s_conn) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
}

static void test_ap_events_do_not_apply_to_a_station(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    CHECK(wifi_conn_on_ap_started(&s_conn) == 0);
    CHECK(wifi_conn_on_ap_stopped(&s_conn) == 0);
    CHECK(wifi_conn_on_ap_station_joined(&s_conn) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    CHECK(s_conn.ap_clients == 0);
}

static void test_ap_clients(void)
{
    init_ap();
    wifi_conn_on_ap_started(&s_conn);
    CHECK(wifi_conn_on_ap_station_joined(&s_conn) == WIFI_CONN_CHANGED_AP_CLIENTS);
    CHECK(wifi_conn_on_ap_station_joined(&s_conn) == WIFI_CONN_CHANGED_AP_CLIENTS);
    CHECK(s_conn.ap_clients == 2);
    CHECK(wifi_conn_on_ap_station_left(&s_conn) == WIFI_CONN_CHANGED_AP_CLIENTS);
    CHECK(wifi_conn_on_ap_station_left(&s_conn) == WIFI_CONN_CHANGED_AP_CLIENTS);
    CHECK(s_conn.ap_clients == 0);
    /* A leave without a join does not go below 0. */
    CHECK(wifi_conn_on_ap_station_left(&s_conn) == 0);
    CHECK(s_conn.ap_clients == 0);
    /* A new start counts from 0. */
    wifi_conn_on_ap_station_joined(&s_conn);
    CHECK(wifi_conn_begin(&s_conn) == (WIFI_CONN_CHANGED_AP_CLIENTS | WIFI_CONN_CHANGED_STATE));
    CHECK(s_conn.ap_clients == 0);
}

static void test_ap_stop_after_start_is_other(void)
{
    init_ap();
    wifi_conn_on_ap_started(&s_conn);
    wifi_conn_on_ap_station_joined(&s_conn);
    CHECK(wifi_conn_on_ap_stopped(&s_conn) == (STATE_AND_REASON | WIFI_CONN_CHANGED_AP_CLIENTS));
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_OTHER);
    CHECK(s_conn.ap_clients == 0);
}

static void test_ap_stop_before_start_is_ap_start(void)
{
    init_ap();
    CHECK(wifi_conn_on_ap_stopped(&s_conn) == STATE_AND_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_AP_START);
}

static void test_ap_start_failed(void)
{
    init_ap();
    CHECK(wifi_conn_on_ap_start_failed(&s_conn) == STATE_AND_REASON);
    CHECK(s_conn.state == WIFI_CONN_STATE_FAILED);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_AP_START);
}

static void test_expected_ap_stops_are_not_failures(void)
{
    init_ap();
    wifi_conn_on_ap_started(&s_conn);
    /* Two restarts: their stop events come after the new start. */
    wifi_conn_expect_ap_stop(&s_conn);
    wifi_conn_begin(&s_conn);
    wifi_conn_expect_ap_stop(&s_conn);
    wifi_conn_begin(&s_conn);
    CHECK(wifi_conn_on_ap_stopped(&s_conn) == 0);
    CHECK(wifi_conn_on_ap_stopped(&s_conn) == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    CHECK(s_conn.ap_stops_requested == 0);
    /* The next one is not expected. */
    CHECK(wifi_conn_on_ap_stopped(&s_conn) == STATE_AND_REASON);
}

static void test_ap_stop_without_event(void)
{
    init_ap();
    wifi_conn_on_ap_started(&s_conn);
    /* The stop failed: no event comes. */
    wifi_conn_expect_ap_stop(&s_conn);
    wifi_conn_cancel_ap_stop(&s_conn);
    CHECK(s_conn.ap_stops_requested == 0);
    wifi_conn_cancel_ap_stop(&s_conn);
    CHECK(s_conn.ap_stops_requested == 0);

    /* The stop gave no event: forgotten when a station link begins. */
    wifi_conn_expect_ap_stop(&s_conn);
    wifi_conn_end(&s_conn);
    CHECK(wifi_conn_store_mode(&s_conn, WIFI_MODE_STATION) == 0);
    CHECK(wifi_conn_begin(&s_conn) >= 0);
    CHECK(s_conn.ap_stops_requested == 0);
}

static void test_expected_ap_stop_after_end(void)
{
    init_ap();
    wifi_conn_on_ap_started(&s_conn);
    wifi_conn_expect_ap_stop(&s_conn);
    wifi_conn_end(&s_conn);
    CHECK(wifi_conn_on_ap_stopped(&s_conn) == 0);
    CHECK(s_conn.ap_stops_requested == 0);
    CHECK(s_conn.state == WIFI_CONN_STATE_IDLE);
    CHECK(s_conn.fail_reason == WIFI_CONN_FAIL_NONE);
}


/* The runtime, with the fakes. */

static void test_runtime_init_is_idle(void)
{
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];
    size_t len = 0xff;
    uint8_t value = 0xff;

    setup_runtime();
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_NONE);
    CHECK(conn_ap_clients() == 0);
    CHECK(wifi_conn_get_ssid(ssid, sizeof(ssid), &len) == 0);
    CHECK(len == 0);
    CHECK(wifi_conn_get_mode(&value) == 0 && value == WIFI_MODE_STATION);
    CHECK(wifi_conn_get_ap_channel(&value) == 0 && value == WIFI_CONN_AP_CHANNEL_DEFAULT);
    CHECK(!wifi_conn_get_ap_active());
    CHECK(s_fake_notify_calls == 0);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_set_and_get(void)
{
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];
    char country[WIFI_COUNTRY_CODE_LEN];
    size_t len = 0;
    uint8_t value = 0;

    setup_runtime();
    CHECK(wifi_conn_set_ssid((const uint8_t *)"my-net", 6) == 0);
    CHECK(wifi_conn_get_ssid(ssid, sizeof(ssid), &len) == 0);
    CHECK(len == 6 && memcmp(ssid, "my-net", 6) == 0);
    CHECK(wifi_conn_get_ssid(ssid, WIFI_CONN_SSID_MAX_LEN - 1, &len) == -EINVAL);
    CHECK(wifi_conn_set_password("short", 5) == -EINVAL);
    CHECK(wifi_conn_set_mode(2) == -EINVAL);
    CHECK(wifi_conn_set_mode(WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_get_mode(&value) == 0 && value == WIFI_MODE_AP);
    CHECK(wifi_conn_set_ap_channel(14) == -EINVAL);
    CHECK(wifi_conn_set_ap_channel(1) == 0);
    CHECK(wifi_conn_get_ap_channel(&value) == 0 && value == 1);
    CHECK(wifi_conn_get_country(country) == 0 && memcmp(country, "WW", 2) == 0);
    CHECK(wifi_conn_set_country("XX", 2) == -EINVAL);
    CHECK(wifi_conn_set_country("SE", 2) == 0);
    CHECK(wifi_conn_get_country(country) == 0 && memcmp(country, "SE", 2) == 0);
    /* Setting is not applying. */
    CHECK(s_fake_sta_connect_calls == 0 && s_fake_ap_start_calls == 0);
    CHECK(s_fake_set_country_calls == 0);
    CHECK(s_fake_notify_calls == 0);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_connect_before_ready(void)
{
    setup_runtime();
    CHECK(wifi_conn_set_ssid((const uint8_t *)"net", 3) == 0);
    CHECK(wifi_conn_connect(NULL) == -EAGAIN);
    CHECK(s_fake_sta_connect_calls == 0);
    CHECK(s_fake_prepare_calls == 0);
    CHECK(s_fake_notify_calls == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
}

static void test_runtime_connect_without_ssid(void)
{
    const char *why = NULL;

    setup_runtime();
    wifi_conn_set_ready();
    CHECK(wifi_conn_connect(&why) == -ENOENT);
    CHECK(why != NULL && strcmp(why, "no SSID set") == 0);
    CHECK(s_fake_prepare_calls == 0);
    CHECK(s_fake_sta_connect_calls == 0);
    CHECK(s_fake_notify_calls == 0);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_connect_ap_channel_not_in_country(void)
{
    const char *why = NULL;

    setup_runtime_with_network();
    CHECK(wifi_conn_set_mode(WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_set_ap_channel(12) == 0);
    CHECK(wifi_conn_connect(&why) == -EINVAL);
    CHECK(why != NULL && strstr(why, "channel") != NULL);
    CHECK(s_fake_prepare_calls == 0);
    CHECK(s_fake_ap_start_calls == 0);
    CHECK(s_fake_set_country_calls == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(s_fake_notify_calls == 0);
    CHECK(s_fake_locks_held == 0);

    /* Channel 12 is one of the 13 channels of SE */
    CHECK(wifi_conn_set_country("SE", 2) == 0);
    CHECK(wifi_conn_connect(&why) == 0);
    CHECK(s_fake_ap_start_calls == 1);
    CHECK(s_fake_ap_channel == 12);
    CHECK(strcmp(s_fake_country_at_start, "SE") == 0);
    CHECK(s_fake_locks_held == 0);
}

/* The stored country reaches the SDK before the start, and only when it
 * changed. */
static void test_runtime_connect_applies_the_country(void)
{
    setup_runtime_with_network();
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_set_country_calls == 1);
    CHECK(strcmp(s_fake_country_at_start, "WW") == 0);

    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_set_country_calls == 1);
    CHECK(s_fake_sta_connect_calls == 2);

    /* Stored while the link runs, applied by the next connect only */
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(wifi_conn_set_country("JP", 2) == 0);
    CHECK(s_fake_set_country_calls == 1);
    CHECK(strcmp(s_fake_country, "WW") == 0);
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_set_country_calls == 2);
    CHECK(strcmp(s_fake_country_at_start, "JP") == 0);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_country_refused_by_sdk(void)
{
    setup_runtime_with_network();
    s_fake_set_country_result = -1;
    CHECK(wifi_conn_connect(NULL) == -EIO);
    CHECK(s_fake_sta_connect_calls == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(s_fake_locks_held == 0);

    /* An AP reports it on the state, as a refused start */
    CHECK(wifi_conn_set_mode(WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_ap_start_calls == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_AP_START);
    CHECK(s_fake_locks_held == 0);
}

/* A scan while the link is idle covers the channels of the stored country;
 * while a link runs, it keeps the country of the link. */
static void test_runtime_scan_applies_the_country_when_idle(void)
{
    setup_runtime();
    CHECK(wifi_conn_set_country("SE", 2) == 0);
    /* Before ready the SDK refuses the scan anyway */
    CHECK(wifi_conn_prepare_scan() == 0);
    CHECK(s_fake_set_country_calls == 0);

    wifi_conn_set_ready();
    CHECK(wifi_conn_prepare_scan() == 0);
    CHECK(s_fake_set_country_calls == 1);
    CHECK(strcmp(s_fake_country, "SE") == 0);
    CHECK(wifi_conn_prepare_scan() == 0);
    CHECK(s_fake_set_country_calls == 1);

    CHECK(wifi_conn_set_ssid((const uint8_t *)"net", 3) == 0);
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(wifi_conn_set_country("US", 2) == 0);
    CHECK(wifi_conn_prepare_scan() == 0);
    CHECK(s_fake_set_country_calls == 1);
    CHECK(strcmp(s_fake_country, "SE") == 0);

    CHECK(wifi_conn_disconnect() == 0);
    s_fake_set_country_result = -1;
    CHECK(wifi_conn_prepare_scan() == -EIO);
    s_fake_set_country_result = 0;
    CHECK(wifi_conn_prepare_scan() == 0);
    CHECK(strcmp(s_fake_country, "US") == 0);
    CHECK(s_fake_locks_held == 0);
}

/* Settings the network module refuses change nothing, not even the running
 * link. */
static void test_runtime_connect_refused_by_network(void)
{
    const char *why = NULL;

    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    s_fake_notify_calls = 0;
    s_fake_link_down_calls = 0;
    s_fake_prepare_result = -EINVAL;
    CHECK(wifi_conn_connect(&why) == -EINVAL);
    CHECK(why != NULL && strcmp(why, "network says no") == 0);
    CHECK(s_fake_sta_connect_calls == 1);
    CHECK(s_fake_sta_disconnect_calls == 0);
    CHECK(s_fake_link_down_calls == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_notify_calls == 0);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_station_flow(void)
{
    setup_runtime_with_network();
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_prepare_calls == 1);
    CHECK(s_fake_prepare_link == NETWORK_LINK_STATION);
    CHECK(s_fake_sta_connect_calls == 1);
    CHECK(s_fake_sta_connect_params.ssid_len == 3);
    CHECK(memcmp(s_fake_sta_connect_params.ssid, "net", 3) == 0);
    CHECK(s_fake_sta_connect_params.key_len == 8);
    CHECK(memcmp(s_fake_sta_connect_params.key, "password", 8) == 0);
    /* The network module runs DHCP. */
    CHECK(s_fake_sta_connect_params.use_dhcp == 0);
    CHECK(s_fake_sta_connect_params.scan_mode == 1);
    CHECK(s_fake_sta_connect_params.pmf_cfg == 1);
    CHECK(s_fake_keepalive_s == WIFI_CONN_KEEPALIVE_S);
    CHECK(s_fake_autoconnect_enable_calls == 1);
    CHECK(s_fake_ap_start_calls == 0);
    /* Nothing to leave on the first join. */
    CHECK(s_fake_sta_disconnect_calls == 0);
    CHECK(s_fake_link_down_calls == 0);
    CHECK(s_fake_notify_calls == 1 && notified(0, "wifi.state"));
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);
    CHECK(!wifi_conn_get_ap_active());

    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTING, 0);
    CHECK(s_fake_notify_calls == 1);
    CHECK(s_fake_link_up_calls == 0);
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_link_up_calls == 1);
    CHECK(s_fake_link_up_netif == &s_fake_netifs[WIFI_MODE_STATION]);
    CHECK(s_fake_notify_calls == 2 && notified(1, "wifi.state"));
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_station_lost(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    s_fake_notify_calls = 0;
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, 16);
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_LOST);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_notify_calls == 2);
    CHECK(notified(0, "wifi.fail_reason"));
    CHECK(notified(1, "wifi.state"));

    /* The rejoin brings the network up again. */
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTING, 0);
    CHECK(s_fake_link_down_calls == 1);
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(s_fake_link_up_calls == 2);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_NONE);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_silent_ap(void)
{
    setup_runtime_connecting();
    s_fake_silent_ms = 60000;
    wifi_conn_check_ap();
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);
    s_fake_silent_ms = 100;
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    wifi_conn_check_ap();
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_probe_calls == 0);
    s_fake_notify_calls = 0;

    s_fake_tick = 10000;
    s_fake_silent_ms = WIFI_CONN_PROBE_MS;
    wifi_conn_check_ap();
    CHECK(s_fake_probe_calls == 1);
    CHECK(s_fake_notify_calls == 0);
    CHECK(s_fake_link_down_calls == 0);

    s_fake_silent_ms = WIFI_CONN_LOST_MS;
    wifi_conn_check_ap();
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_LOST);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_notify_calls == 2);
    CHECK(notified(0, "wifi.fail_reason"));
    CHECK(notified(1, "wifi.state"));

    /* The SDK keeps the link, and the AP comes back. */
    s_fake_silent_ms = 100;
    wifi_conn_check_ap();
    CHECK(s_fake_probe_calls == 2);
    CHECK(s_fake_link_up_calls == 1);
    s_fake_tick += WIFI_CONN_RECOVERED_MS;
    wifi_conn_check_ap();
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_NONE);
    CHECK(s_fake_link_up_calls == 2);
    CHECK(s_fake_link_up_netif == &s_fake_netifs[WIFI_MODE_STATION]);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_silence_not_known(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    wifi_conn_check_ap();
    /* The SDK has no AP any more: its disconnect event is on the way. */
    s_fake_tick = 10000;
    s_fake_silent_ms = 60000;
    s_fake_silence_result = -ENOTCONN;
    wifi_conn_check_ap();
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_probe_calls == 0);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_disconnect_after_silence(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    wifi_conn_check_ap();
    s_fake_tick = 10000;
    s_fake_silent_ms = WIFI_CONN_LOST_MS;
    wifi_conn_check_ap();
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(wifi_conn_disconnect() == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    s_fake_silent_ms = 0;
    wifi_conn_check_ap();
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(s_fake_link_up_calls == 1);
}

static void test_runtime_station_left_by_the_stack(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    s_fake_notify_calls = 0;
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH);
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_LOST);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_notify_calls == 2);

    /* The stack joins again: the network comes up again. */
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTING, 0);
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_link_up_calls == 2);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_connect_while_active_leaves_first(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_autoconnect_disable_calls == 1);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(s_fake_remove_vif_calls == 0);
    CHECK(s_fake_sta_connect_calls == 2);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);

    /* The old network is left on request: not a failure. */
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);

    /* Not connected yet: the running join is stopped instead. */
    s_fake_sta_disconnect_result = -1;
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_sta_disconnect_calls == 2);
    CHECK(s_fake_remove_vif_calls == 1);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_connect_rejected_by_sdk(void)
{
    setup_runtime_with_network();
    s_fake_sta_connect_result = -1;
    CHECK(wifi_conn_connect(NULL) == -EIO);
    CHECK(s_fake_autoconnect_enable_calls == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(s_fake_locks_held == 0);

    /* Later events of the refused join are ignored. */
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(s_fake_link_up_calls == 0);
}

static void test_runtime_autoconnect_rejected_by_sdk(void)
{
    setup_runtime_with_network();
    s_fake_autoconnect_enable_result = -1;
    CHECK(wifi_conn_connect(NULL) == -EIO);
    CHECK(s_fake_sta_connect_calls == 1);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
}

static void test_runtime_disconnect(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    s_fake_notify_calls = 0;
    CHECK(wifi_conn_disconnect() == 0);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_autoconnect_disable_calls == 1);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(s_fake_notify_calls == 1 && notified(0, "wifi.state"));

    /* The leave event changes nothing. */
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DISCONNECT_BY_USER_WITH_DEAUTH);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(s_fake_link_down_calls == 1);

    /* Not active: autoconnect is disabled, but there is nothing to leave. */
    CHECK(wifi_conn_disconnect() == 0);
    CHECK(s_fake_autoconnect_disable_calls == 2);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(s_fake_ap_stop_calls == 0);
    CHECK(s_fake_notify_calls == 1);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_disconnect_before_ready(void)
{
    setup_runtime();
    CHECK(wifi_conn_disconnect() == 0);
    CHECK(s_fake_autoconnect_disable_calls == 0);
    CHECK(s_fake_sta_disconnect_calls == 0);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_disconnect_rejected_by_sdk(void)
{
    setup_runtime_connecting();
    s_fake_autoconnect_disable_result = -1;
    CHECK(wifi_conn_disconnect() == -EIO);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
}

static void test_runtime_failed_join_notifies_reason_first(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_AUTHENTICATION_FAILURE);
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_AUTH);
    /* The network was never up. */
    CHECK(s_fake_link_down_calls == 0);
    CHECK(s_fake_notify_calls == 2);
    CHECK(notified(0, "wifi.fail_reason"));
    CHECK(notified(1, "wifi.state"));
}

/* The AP rejects a WPA3 password: the SDK gives its disconnect before or
 * after the answer. */
static void test_runtime_wrong_wpa3_password(void)
{
    setup_runtime_connecting();
    wifi_conn_password_rejected();
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_NOT_CONNECTION);
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_AUTH);
    CHECK(s_fake_delay_calls == 0);

    setup_runtime_connecting();
    s_fake_reject_in_delay = true;
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_NOT_CONNECTION);
    CHECK(s_fake_delay_calls == 1);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_AUTH);
    /* The reason stays while the deck tries again. */
    CHECK(s_fake_notify_calls == 2);
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_NOT_CONNECTION);
    CHECK(s_fake_notify_calls == 2);
}

/* The network is not found in some of the joins after a wrong password. */
static void test_runtime_wrong_password_is_kept_while_retrying(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_CONNECTION);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_AUTH);
    s_fake_notify_calls = 0;
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_AUTH);
    CHECK(s_fake_notify_calls == 0);

    /* A new join starts over. */
    CHECK(wifi_conn_connect(NULL) == 0);
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTING, 0);
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_NOT_FOUND);
    /* Another failure than not found is told. */
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_AUTHENTICATION_FAILURE);
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, 1);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_OTHER);
}

static void test_runtime_disconnect_by_the_ap_is_not_a_wrong_password(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_NOT_CONNECTION);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_OTHER);

    /* An answer counts for its own join only, also when a new one is asked for. */
    setup_runtime_connecting();
    wifi_conn_password_rejected();
    CHECK(wifi_conn_connect(NULL) == 0);
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTING, 0);
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_NOT_CONNECTION);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_OTHER);
    setup_runtime_connecting();
    wifi_conn_password_rejected();
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_AUTHENTICATION_FAILURE);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_AUTH);
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_DEAUTH_BY_AP_WHEN_NOT_CONNECTION);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_OTHER);
}

static void test_runtime_ap_flow(void)
{
    uint8_t mode = 0xff;
    uint8_t channel = 0xff;
    bool connected = true;

    setup_runtime_with_network();
    CHECK(wifi_conn_set_mode(WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_set_ap_channel(11) == 0);
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_prepare_calls == 1);
    CHECK(s_fake_prepare_link == NETWORK_LINK_AP);
    CHECK(s_fake_sta_connect_calls == 0);
    CHECK(s_fake_autoconnect_enable_calls == 0);
    CHECK(s_fake_ap_start_calls == 1);
    CHECK(strcmp(s_fake_ap_ssid, "net") == 0);
    CHECK(!s_fake_ap_key_null && strcmp(s_fake_ap_key, "password") == 0);
    CHECK(!s_fake_ap_akm_null && strcmp(s_fake_ap_akm, "WPA2") == 0);
    CHECK(s_fake_ap_channel == 11);
    /* The network module runs the DHCP server. */
    CHECK(!s_fake_ap_use_dhcpd);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);
    CHECK(wifi_conn_get_ap_active());
    CHECK(wifi_conn_get_link(&mode, &channel, &connected) == 0);
    CHECK(mode == WIFI_MODE_AP && channel == 11 && !connected);
    CHECK(s_fake_notify_calls == 1 && notified(0, "wifi.state"));

    wifi_conn_handle_event(CODE_WIFI_ON_AP_STARTED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_link_up_calls == 1);
    CHECK(s_fake_link_up_netif == &s_fake_netifs[WIFI_MODE_AP]);
    CHECK(wifi_conn_get_link(&mode, &channel, &connected) == 0);
    CHECK(connected);
    CHECK(s_fake_notify_calls == 2 && notified(1, "wifi.state"));

    wifi_conn_handle_event(CODE_WIFI_ON_AP_STA_ADD, 0);
    CHECK(conn_ap_clients() == 1);
    CHECK(s_fake_notify_calls == 3 && notified(2, "wifi.ap_clients"));
    wifi_conn_handle_event(CODE_WIFI_ON_AP_STA_DEL, 0);
    CHECK(conn_ap_clients() == 0);
    CHECK(s_fake_notify_calls == 4 && notified(3, "wifi.ap_clients"));
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_open_ap(void)
{
    setup_runtime_with_network();
    CHECK(wifi_conn_set_password(NULL, 0) == 0);
    CHECK(wifi_conn_set_mode(WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_ap_start_calls == 1);
    CHECK(s_fake_ap_key_null);
    CHECK(s_fake_ap_akm_null);
    CHECK(s_fake_ap_channel == WIFI_CONN_AP_CHANNEL_DEFAULT);
}

/* A refused AP start is reported on the state, like a station that cannot
 * join. */
static void test_runtime_ap_start_rejected_by_sdk(void)
{
    setup_runtime_with_network();
    CHECK(wifi_conn_set_mode(WIFI_MODE_AP) == 0);
    s_fake_ap_start_result = -1;
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_AP_START);
    CHECK(s_fake_notify_calls == 2);
    CHECK(notified(0, "wifi.fail_reason"));
    CHECK(notified(1, "wifi.state"));
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_ap_disconnect(void)
{
    setup_runtime_ap_started();
    wifi_conn_handle_event(CODE_WIFI_ON_AP_STA_ADD, 0);
    s_fake_notify_calls = 0;
    CHECK(wifi_conn_disconnect() == 0);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_ap_stop_calls == 1);
    CHECK(s_fake_autoconnect_disable_calls == 0);
    CHECK(s_fake_sta_disconnect_calls == 0);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(conn_ap_clients() == 0);
    CHECK(!wifi_conn_get_ap_active());
    CHECK(s_fake_notify_calls == 2);
    CHECK(notified(0, "wifi.state"));
    CHECK(notified(1, "wifi.ap_clients"));

    /* The stop event that follows is not a failure. */
    wifi_conn_handle_event(CODE_WIFI_ON_AP_STOPPED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_NONE);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_notify_calls == 2);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_ap_stop_rejected_by_sdk(void)
{
    setup_runtime_ap_started();
    s_fake_ap_stop_result = -1;
    CHECK(wifi_conn_disconnect() == -EIO);
    CHECK(conn_state() == WIFI_CONN_STATE_IDLE);

    /* No stop is expected any more: a new AP that stops fails. */
    s_fake_ap_stop_result = 0;
    CHECK(wifi_conn_connect(NULL) == 0);
    wifi_conn_handle_event(CODE_WIFI_ON_AP_STARTED, 0);
    wifi_conn_handle_event(CODE_WIFI_ON_AP_STOPPED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_OTHER);
}

static void test_runtime_ap_stops_unexpectedly(void)
{
    setup_runtime_ap_started();
    wifi_conn_handle_event(CODE_WIFI_ON_AP_STOPPED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_FAILED);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_OTHER);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_notify_calls == 2);
    CHECK(notified(0, "wifi.fail_reason"));
    CHECK(notified(1, "wifi.state"));
    /* The AP is still asked for, until a disconnect. */
    CHECK(wifi_conn_get_ap_active());
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_ap_to_station(void)
{
    setup_runtime_ap_started();
    CHECK(wifi_conn_set_mode(WIFI_MODE_STATION) == 0);
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_prepare_link == NETWORK_LINK_STATION);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_ap_stop_calls == 1);
    /* The AP is stopped, not the station. */
    CHECK(s_fake_autoconnect_disable_calls == 0);
    CHECK(s_fake_sta_disconnect_calls == 0);
    CHECK(s_fake_sta_connect_calls == 1);
    CHECK(!wifi_conn_get_ap_active());

    /* The stop of the old AP comes in during the join. */
    wifi_conn_handle_event(CODE_WIFI_ON_AP_STOPPED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);
    CHECK(conn_fail_reason() == WIFI_CONN_FAIL_NONE);
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_link_up_netif == &s_fake_netifs[WIFI_MODE_STATION]);
    CHECK(s_fake_locks_held == 0);
}

static void test_runtime_station_to_ap(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_CONNECTED, 0);
    CHECK(wifi_conn_set_mode(WIFI_MODE_AP) == 0);
    CHECK(wifi_conn_connect(NULL) == 0);
    CHECK(s_fake_link_down_calls == 1);
    CHECK(s_fake_autoconnect_disable_calls == 1);
    CHECK(s_fake_sta_disconnect_calls == 1);
    CHECK(s_fake_ap_stop_calls == 0);
    CHECK(s_fake_ap_start_calls == 1);

    /* The leave of the old network is ignored by the AP. */
    wifi_conn_handle_event(CODE_WIFI_ON_DISCONNECT, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);
    wifi_conn_handle_event(CODE_WIFI_ON_AP_STARTED, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTED);
    CHECK(s_fake_link_up_netif == &s_fake_netifs[WIFI_MODE_AP]);
}

static void test_runtime_other_event_is_ignored(void)
{
    setup_runtime_connecting();
    wifi_conn_handle_event(CODE_WIFI_ON_SCAN_DONE, 0);
    wifi_conn_handle_event(CODE_WIFI_ON_GOT_IP, 0);
    CHECK(conn_state() == WIFI_CONN_STATE_CONNECTING);
    CHECK(s_fake_notify_calls == 0);
    CHECK(s_fake_link_up_calls == 0);
}

static void test_runtime_get_rejects_null(void)
{
    uint8_t ssid[WIFI_CONN_SSID_MAX_LEN];
    size_t len;
    uint8_t value;
    bool connected;

    setup_runtime();
    CHECK(wifi_conn_get_state(NULL) == -EINVAL);
    CHECK(wifi_conn_get_fail_reason(NULL) == -EINVAL);
    CHECK(wifi_conn_get_ap_clients(NULL) == -EINVAL);
    CHECK(wifi_conn_get_mode(NULL) == -EINVAL);
    CHECK(wifi_conn_get_ap_channel(NULL) == -EINVAL);
    CHECK(wifi_conn_get_ssid(NULL, sizeof(ssid), &len) == -EINVAL);
    CHECK(wifi_conn_get_ssid(ssid, sizeof(ssid), NULL) == -EINVAL);
    CHECK(wifi_conn_get_link(NULL, &value, &connected) == -EINVAL);
}

int main(void)
{
    test_values_are_the_protocol_values();
    test_reset_gives_the_defaults();
    test_ssid_length();
    test_ssid_is_bytes();
    test_password_length();
    test_password_with_nul_is_refused();
    test_password_is_printable_ascii();
    test_mode();
    test_ap_channel();
    test_country();
    test_check();
    test_successful_join();
    test_ap_not_found();
    test_wrong_password();
    test_fail_reason_of();
    test_deauth_after_connected_is_lost();
    test_user_disconnect_is_not_a_failure();
    test_leave_during_a_join_is_not_a_failure();
    test_stack_disconnect_is_a_failure();
    test_leave_is_forgotten_when_a_join_starts();
    test_leave_is_forgotten_when_a_join_is_done();
    test_silent_ap_is_probed_then_lost();
    test_silence_before_the_join_does_not_count();
    test_ap_heard_again_is_connected_after_a_while();
    test_restarted_ap_stays_failed_until_the_rejoin();
    test_silence_is_ignored_when_not_joined();
    test_begin_resets_fail_reason();
    test_retries_stay_failed();
    test_join_after_failure_clears_it();
    test_end_idles_and_ignores_later_events();
    test_end_keeps_fail_reason();
    test_begin_applies_mode_and_channel();
    test_ap_start();
    test_ap_events_do_not_apply_to_a_station();
    test_ap_clients();
    test_ap_stop_after_start_is_other();
    test_ap_stop_before_start_is_ap_start();
    test_ap_start_failed();
    test_expected_ap_stops_are_not_failures();
    test_expected_ap_stop_after_end();
    test_ap_stop_without_event();
    test_runtime_init_is_idle();
    test_runtime_set_and_get();
    test_runtime_connect_before_ready();
    test_runtime_connect_without_ssid();
    test_runtime_connect_ap_channel_not_in_country();
    test_runtime_connect_applies_the_country();
    test_runtime_country_refused_by_sdk();
    test_runtime_scan_applies_the_country_when_idle();
    test_runtime_connect_refused_by_network();
    test_runtime_station_flow();
    test_runtime_station_lost();
    test_runtime_silent_ap();
    test_runtime_silence_not_known();
    test_runtime_disconnect_after_silence();
    test_runtime_station_left_by_the_stack();
    test_runtime_connect_while_active_leaves_first();
    test_runtime_connect_rejected_by_sdk();
    test_runtime_autoconnect_rejected_by_sdk();
    test_runtime_disconnect();
    test_runtime_disconnect_before_ready();
    test_runtime_disconnect_rejected_by_sdk();
    test_runtime_failed_join_notifies_reason_first();
    test_runtime_wrong_wpa3_password();
    test_runtime_wrong_password_is_kept_while_retrying();
    test_runtime_disconnect_by_the_ap_is_not_a_wrong_password();
    test_runtime_ap_flow();
    test_runtime_open_ap();
    test_runtime_ap_start_rejected_by_sdk();
    test_runtime_ap_disconnect();
    test_runtime_ap_stop_rejected_by_sdk();
    test_runtime_ap_stops_unexpectedly();
    test_runtime_ap_to_station();
    test_runtime_station_to_ap();
    test_runtime_other_event_is_ignored();
    test_runtime_get_rejects_null();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("wifi conn tests passed\n");
    return EXIT_SUCCESS;
}

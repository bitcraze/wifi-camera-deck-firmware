#include "wifi_conn.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures;

#define CHECK(cond_)                                                       \
    do {                                                                   \
        if (!(cond_)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond_);        \
            s_failures++;                                                  \
        }                                                                  \
    } while (0)

#define STATE_AND_REASON (WIFI_CONN_CHANGED_STATE | WIFI_CONN_CHANGED_FAIL_REASON)

static wifi_conn_t s_conn;

static void init_with_network(void)
{
    wifi_conn_init(&s_conn);
    CHECK(wifi_conn_set_ssid(&s_conn, (const uint8_t *)"net", 3) == 0);
    CHECK(wifi_conn_set_password(&s_conn, "password", 8) == 0);
}

static void test_init_is_disconnected_without_network(void)
{
    wifi_conn_init(&s_conn);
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

    wifi_conn_init(&s_conn);
    CHECK(wifi_conn_set_ssid(&s_conn, ssid, 0) == -EINVAL);
    CHECK(wifi_conn_set_ssid(&s_conn, ssid, WIFI_CONN_SSID_MAX_LEN + 1) == -EINVAL);
    CHECK(wifi_conn_set_ssid(&s_conn, ssid, WIFI_CONN_SSID_MAX_LEN) == 0);
    CHECK(s_conn.ssid_len == WIFI_CONN_SSID_MAX_LEN);
}

static void test_ssid_is_bytes(void)
{
    const uint8_t ssid[] = { 0xff, 0x00, 'x' };

    wifi_conn_init(&s_conn);
    CHECK(wifi_conn_set_ssid(&s_conn, ssid, sizeof(ssid)) == 0);
    CHECK(s_conn.ssid_len == sizeof(ssid));
    CHECK(memcmp(s_conn.ssid, ssid, sizeof(ssid)) == 0);
    /* A shorter SSID leaves no bytes of the longer one. */
    CHECK(wifi_conn_set_ssid(&s_conn, (const uint8_t *)"a", 1) == 0);
    CHECK(s_conn.ssid[1] == 0 && s_conn.ssid[2] == 0);
}

static void test_password_length(void)
{
    char password[WIFI_CONN_PASSWORD_MAX_LEN + 1];
    memset(password, 'p', sizeof(password));

    wifi_conn_init(&s_conn);
    CHECK(wifi_conn_set_password(&s_conn, password, 1) == -EINVAL);
    CHECK(wifi_conn_set_password(&s_conn, password, WIFI_CONN_PASSWORD_MIN_LEN - 1) == -EINVAL);
    CHECK(wifi_conn_set_password(&s_conn, password, WIFI_CONN_PASSWORD_MAX_LEN + 1) == -EINVAL);
    CHECK(wifi_conn_set_password(&s_conn, password, WIFI_CONN_PASSWORD_MIN_LEN) == 0);
    CHECK(wifi_conn_set_password(&s_conn, password, WIFI_CONN_PASSWORD_MAX_LEN) == 0);
    CHECK(s_conn.password_len == WIFI_CONN_PASSWORD_MAX_LEN);
    CHECK(s_conn.password[WIFI_CONN_PASSWORD_MAX_LEN] == '\0');
    /* Open network */
    CHECK(wifi_conn_set_password(&s_conn, NULL, 0) == 0);
    CHECK(s_conn.password_len == 0);
    CHECK(s_conn.password[0] == '\0');
}

static void test_password_with_nul_is_refused(void)
{
    wifi_conn_init(&s_conn);
    CHECK(wifi_conn_set_password(&s_conn, "pass\0word", 9) == -EINVAL);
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

static void test_retries_alternate_connecting_and_failed(void)
{
    init_with_network();
    wifi_conn_begin(&s_conn);
    wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL);
    CHECK(wifi_conn_on_connecting(&s_conn) == WIFI_CONN_CHANGED_STATE);
    CHECK(s_conn.state == WIFI_CONN_STATE_CONNECTING);
    /* The same reason again changes only the state. */
    CHECK(wifi_conn_on_disconnect(&s_conn, WIFI_CONN_CODE_SCAN_NO_BSSID_AND_CHANNEL) ==
          WIFI_CONN_CHANGED_STATE);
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

int main(void)
{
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
    test_retries_alternate_connecting_and_failed();
    test_end_disconnects_and_ignores_later_events();
    test_end_keeps_fail_reason();
    test_dhcp_timeout();
    test_no_dhcp_timeout_with_ip();
    test_lost_ip_restarts_dhcp_timeout();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("wifi conn tests passed\n");
    return EXIT_SUCCESS;
}

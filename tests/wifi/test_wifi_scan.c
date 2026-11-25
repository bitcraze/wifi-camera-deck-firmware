#include "wifi_scan.h"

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

static const uint8_t BSSID[WIFI_SCAN_BSSID_LEN] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06 };

static wifi_scan_list_t s_list;

static void add_named(const char *ssid, int8_t rssi)
{
    wifi_scan_list_add(&s_list, (const uint8_t *)ssid, strlen(ssid), rssi, 6, 4, BSSID);
}

static void test_init_is_idle_and_empty(void)
{
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len;

    wifi_scan_list_init(&s_list);
    CHECK(s_list.state == WIFI_SCAN_STATE_IDLE);
    CHECK(s_list.count == 0);
    CHECK(wifi_scan_list_encode(&s_list, 0, buf, sizeof(buf), &len) == -EAGAIN);
}

static void test_scan_lifecycle(void)
{
    wifi_scan_list_init(&s_list);
    CHECK(wifi_scan_list_begin(&s_list, 100) == 0);
    CHECK(s_list.state == WIFI_SCAN_STATE_SCANNING);
    add_named("net-a", -40);
    add_named("net-b", -70);
    CHECK(s_list.count == 2);
    CHECK(wifi_scan_list_finish(&s_list));
    CHECK(s_list.state == WIFI_SCAN_STATE_DONE);
    CHECK(s_list.count == 2);
    /* A second finish changes nothing. */
    CHECK(!wifi_scan_list_finish(&s_list));
}

static void test_begin_while_scanning_is_busy(void)
{
    wifi_scan_list_init(&s_list);
    CHECK(wifi_scan_list_begin(&s_list, 1000) == 0);
    CHECK(wifi_scan_list_begin(&s_list, 1000 + WIFI_SCAN_TIMEOUT_MS - 1) == -EBUSY);
}

static void test_begin_after_timeout_restarts(void)
{
    wifi_scan_list_init(&s_list);
    CHECK(wifi_scan_list_begin(&s_list, 1000) == 0);
    add_named("old", -50);
    CHECK(wifi_scan_list_begin(&s_list, 1000 + WIFI_SCAN_TIMEOUT_MS) == 0);
    CHECK(s_list.state == WIFI_SCAN_STATE_SCANNING);
    CHECK(s_list.count == 0);
}

static void test_begin_timeout_across_wrap(void)
{
    wifi_scan_list_init(&s_list);
    CHECK(wifi_scan_list_begin(&s_list, UINT32_MAX - 10) == 0);
    CHECK(wifi_scan_list_begin(&s_list, 100) == -EBUSY);
    CHECK(wifi_scan_list_begin(&s_list, WIFI_SCAN_TIMEOUT_MS) == 0);
}

static void test_new_scan_replaces_done_list(void)
{
    wifi_scan_list_init(&s_list);
    CHECK(wifi_scan_list_begin(&s_list, 0) == 0);
    add_named("first", -50);
    CHECK(wifi_scan_list_finish(&s_list));
    CHECK(wifi_scan_list_begin(&s_list, 1) == 0);
    CHECK(s_list.count == 0);
}

static void test_add_ignored_when_not_scanning(void)
{
    wifi_scan_list_init(&s_list);
    add_named("idle", -50);
    CHECK(s_list.count == 0);
    CHECK(wifi_scan_list_begin(&s_list, 0) == 0);
    CHECK(wifi_scan_list_finish(&s_list));
    add_named("late", -50);
    CHECK(s_list.count == 0);
}

static void test_add_stops_when_full(void)
{
    wifi_scan_list_init(&s_list);
    CHECK(wifi_scan_list_begin(&s_list, 0) == 0);
    for (int i = 0; i < WIFI_SCAN_MAX_APS + 5; i++) {
        add_named("x", -50);
    }
    CHECK(s_list.count == WIFI_SCAN_MAX_APS);
}

static void test_fail_empties_list(void)
{
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len;

    wifi_scan_list_init(&s_list);
    CHECK(wifi_scan_list_begin(&s_list, 0) == 0);
    add_named("x", -50);
    CHECK(wifi_scan_list_fail(&s_list));
    CHECK(s_list.state == WIFI_SCAN_STATE_FAILED);
    CHECK(s_list.count == 0);
    CHECK(!wifi_scan_list_fail(&s_list));
    CHECK(wifi_scan_list_encode(&s_list, 0, buf, sizeof(buf), &len) == -EAGAIN);
    /* A failed scan does not block a new one. */
    CHECK(wifi_scan_list_begin(&s_list, 1) == 0);
}

static void test_encode(void)
{
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len = 0;
    const uint8_t expected[] = { 5, 'n', 'e', 't', '-', 'a', (uint8_t)-40, 6, 4, 1, 2, 3, 4, 5, 6 };

    wifi_scan_list_init(&s_list);
    CHECK(wifi_scan_list_begin(&s_list, 0) == 0);
    add_named("net-a", -40);
    CHECK(wifi_scan_list_encode(&s_list, 0, buf, sizeof(buf), &len) == -EAGAIN);
    CHECK(wifi_scan_list_finish(&s_list));
    CHECK(wifi_scan_list_encode(&s_list, 0, buf, sizeof(buf), &len) == 0);
    CHECK(len == sizeof(expected));
    CHECK(memcmp(buf, expected, sizeof(expected)) == 0);
    CHECK(wifi_scan_list_encode(&s_list, 1, buf, sizeof(buf), &len) == -ERANGE);
    CHECK(wifi_scan_list_encode(&s_list, 0, buf, WIFI_SCAN_RESULT_MAX_BYTES - 1, &len) == -EINVAL);
}

static void test_encode_hidden_and_longest_ssid(void)
{
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    uint8_t long_ssid[WIFI_SCAN_SSID_MAX_LEN + 3];
    size_t len = 0;

    memset(long_ssid, 'L', sizeof(long_ssid));
    wifi_scan_list_init(&s_list);
    CHECK(wifi_scan_list_begin(&s_list, 0) == 0);
    wifi_scan_list_add(&s_list, NULL, 0, -90, 11, 0, BSSID);
    wifi_scan_list_add(&s_list, long_ssid, sizeof(long_ssid), -30, 1, 3, BSSID);
    CHECK(wifi_scan_list_finish(&s_list));

    CHECK(wifi_scan_list_encode(&s_list, 0, buf, sizeof(buf), &len) == 0);
    CHECK(len == 1 + 3 + WIFI_SCAN_BSSID_LEN);
    CHECK(buf[0] == 0);
    CHECK((int8_t)buf[1] == -90);
    CHECK(buf[2] == 11);

    CHECK(wifi_scan_list_encode(&s_list, 1, buf, sizeof(buf), &len) == 0);
    CHECK(len == WIFI_SCAN_RESULT_MAX_BYTES);
    CHECK(buf[0] == WIFI_SCAN_SSID_MAX_LEN);
    CHECK(buf[WIFI_SCAN_SSID_MAX_LEN] == 'L');
    CHECK((int8_t)buf[1 + WIFI_SCAN_SSID_MAX_LEN] == -30);
}

static void test_result_fits_in_message(void)
{
    /* VALUE response: kind, request id, type, len, then the data, at most
     * 64 bytes. */
    CHECK(4 + WIFI_SCAN_RESULT_MAX_BYTES <= 64);
}

int main(void)
{
    test_init_is_idle_and_empty();
    test_scan_lifecycle();
    test_begin_while_scanning_is_busy();
    test_begin_after_timeout_restarts();
    test_begin_timeout_across_wrap();
    test_new_scan_replaces_done_list();
    test_add_ignored_when_not_scanning();
    test_add_stops_when_full();
    test_fail_empties_list();
    test_encode();
    test_encode_hidden_and_longest_ssid();
    test_result_fits_in_message();

    if (s_failures != 0) {
        printf("%d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("wifi scan tests passed\n");
    return EXIT_SUCCESS;
}

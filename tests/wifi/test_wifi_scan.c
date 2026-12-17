#include "wifi_scan.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "wifi_mgmr_ext.h"

#include "apiservice.h"

static int s_failures;

#define CHECK(cond_)                                                       \
    do {                                                                   \
        if (!(cond_)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond_);        \
            s_failures++;                                                  \
        }                                                                  \
    } while (0)

/* Fakes of the SDK, FreeRTOS and the API Service, set up and inspected by
 * the tests of the scan runtime. */

#define FAKE_MAX_ITEMS (WIFI_SCAN_MAX_APS + 2)

static StaticSemaphore_t *s_fake_lock;
static TickType_t s_fake_tick;
static int s_fake_sta_scan_result;
static int s_fake_sta_scan_calls;
static int s_fake_scan_ap_all_calls;
static wifi_mgmr_scan_item_t s_fake_items[FAKE_MAX_ITEMS];
static size_t s_fake_item_count;
static int s_fake_notify_calls;
static const char *s_fake_notify_path;

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    storage->taken = false;
    s_fake_lock = storage;
    return storage;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t wait)
{
    (void)wait;
    CHECK(!semaphore->taken);
    semaphore->taken = true;
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    CHECK(semaphore->taken);
    semaphore->taken = false;
    return pdTRUE;
}

TickType_t xTaskGetTickCount(void)
{
    return s_fake_tick;
}

int wifi_mgmr_sta_scan(const wifi_mgmr_scan_params_t *config)
{
    CHECK(config != NULL);
    CHECK(s_fake_lock->taken);
    s_fake_sta_scan_calls++;
    return s_fake_sta_scan_result;
}

int wifi_mgmr_scan_ap_all(void *env, void *arg, scan_item_cb_t cb)
{
    CHECK(s_fake_lock->taken);
    s_fake_scan_ap_all_calls++;
    for (size_t i = 0; i < s_fake_item_count; i++) {
        cb(env, arg, &s_fake_items[i]);
    }
    return 0;
}

void apiservice_notify(const char *path)
{
    CHECK(!s_fake_lock->taken);
    s_fake_notify_calls++;
    s_fake_notify_path = path;
}

static void fake_reset(void)
{
    s_fake_lock = NULL;
    s_fake_tick = 0;
    s_fake_sta_scan_result = 0;
    s_fake_sta_scan_calls = 0;
    s_fake_scan_ap_all_calls = 0;
    memset(s_fake_items, 0, sizeof(s_fake_items));
    s_fake_item_count = 0;
    s_fake_notify_calls = 0;
    s_fake_notify_path = NULL;
}

static void fake_add_item(const char *ssid, int ssid_len, uint32_t lastseen)
{
    wifi_mgmr_scan_item_t *item = &s_fake_items[s_fake_item_count++];
    memset(item, 0, sizeof(*item));
    item->timestamp_lastseen = lastseen;
    item->ssid_len = ssid_len;
    if (ssid_len > 0) {
        memcpy(item->ssid, ssid, (size_t)ssid_len);
    }
    item->rssi = -55;
    item->channel = 11;
    item->auth = 3;
    for (size_t i = 0; i < sizeof(item->bssid); i++) {
        item->bssid[i] = (uint8_t)(0xa0 + i);
    }
}

static uint8_t scan_state(void)
{
    uint8_t state = 0xff;
    CHECK(wifi_scan_get_state(&state) == 0);
    return state;
}

static uint8_t scan_count(void)
{
    uint8_t count = 0xff;
    CHECK(wifi_scan_get_count(&count) == 0);
    return count;
}

static void setup_runtime(void)
{
    fake_reset();
    wifi_scan_init();
    s_fake_tick = 1000;
}

static const wifi_channel_t CHANNEL_6_WIDE = { .center_freq = 2447, .width = 40 };

static const uint8_t BSSID[WIFI_SCAN_BSSID_LEN] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06 };

static wifi_scan_list_t s_list;

static void add_named(const char *ssid, int8_t rssi)
{
    wifi_scan_list_add(&s_list, (const uint8_t *)ssid, strlen(ssid), rssi, 6, 4, BSSID, CHANNEL_6_WIDE);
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
    const uint8_t expected[] = { 5, 'n', 'e', 't', '-', 'a', (uint8_t)-40, 6, 4, 1, 2, 3, 4, 5, 6,
                                 40, 0x8f, 0x09 };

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
    wifi_scan_list_add(&s_list, NULL, 0, -90, 11, 0, BSSID, (wifi_channel_t){ 0 });
    wifi_scan_list_add(&s_list, long_ssid, sizeof(long_ssid), -30, 1, 3, BSSID, CHANNEL_6_WIDE);
    CHECK(wifi_scan_list_finish(&s_list));

    CHECK(wifi_scan_list_encode(&s_list, 0, buf, sizeof(buf), &len) == 0);
    CHECK(len == 1 + 3 + WIFI_SCAN_BSSID_LEN + 3);
    CHECK(buf[10] == 0 && buf[11] == 0 && buf[12] == 0);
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

static void test_runtime_init_is_idle(void)
{
    setup_runtime();
    CHECK(scan_state() == WIFI_SCAN_STATE_IDLE);
    CHECK(scan_count() == 0);
    CHECK(s_fake_notify_calls == 0);
}

static void test_runtime_scan_flow(void)
{
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len = 0;

    setup_runtime();
    CHECK(wifi_scan_start() == 0);
    CHECK(s_fake_sta_scan_calls == 1);
    CHECK(s_fake_notify_calls == 1);
    CHECK(s_fake_notify_path != NULL && strcmp(s_fake_notify_path, "wifi.scan_state") == 0);
    CHECK(scan_state() == WIFI_SCAN_STATE_SCANNING);
    CHECK(scan_count() == 0);
    CHECK(wifi_scan_get_result(0, buf, sizeof(buf), &len) == -EAGAIN);

    fake_add_item("net-a", 5, 1200);
    fake_add_item("net-bb", 6, 1300);
    s_fake_items[0].bssid[5] = 0;
    /* The last frame of an AP counts. */
    wifi_scan_store_channel(s_fake_items[1].bssid, -50, (wifi_channel_t){ .center_freq = 2462, .width = 20 });
    wifi_scan_store_channel(s_fake_items[1].bssid, -50, (wifi_channel_t){ .center_freq = 2452, .width = 40 });
    s_fake_tick = 3000;
    wifi_scan_collect();
    CHECK(s_fake_scan_ap_all_calls == 1);
    CHECK(s_fake_notify_calls == 2);
    CHECK(scan_state() == WIFI_SCAN_STATE_DONE);
    CHECK(scan_count() == 2);

    CHECK(wifi_scan_get_result(1, buf, sizeof(buf), &len) == 0);
    CHECK(len == 1 + 6 + 3 + WIFI_SCAN_BSSID_LEN + 3);
    CHECK(buf[0] == 6);
    CHECK(memcmp(&buf[1], "net-bb", 6) == 0);
    CHECK((int8_t)buf[7] == -55);
    CHECK(buf[8] == 11);
    CHECK(buf[9] == 3);
    CHECK(buf[10] == 0xa0 && buf[15] == 0xa5);
    CHECK(buf[16] == 40);
    CHECK((buf[17] | (buf[18] << 8)) == 2452);
    /* No frame seen: not known. */
    CHECK(wifi_scan_get_result(0, buf, sizeof(buf), &len) == 0);
    CHECK(buf[15] == 0 && buf[16] == 0 && buf[17] == 0);
    CHECK(wifi_scan_get_result(2, buf, sizeof(buf), &len) == -ERANGE);
}

static void test_runtime_start_while_scanning_is_busy(void)
{
    setup_runtime();
    CHECK(wifi_scan_start() == 0);
    s_fake_tick += WIFI_SCAN_TIMEOUT_MS - 1;
    CHECK(wifi_scan_start() == -EBUSY);
    /* Neither the SDK nor the client hear of the refused start. */
    CHECK(s_fake_sta_scan_calls == 1);
    CHECK(s_fake_notify_calls == 1);
    CHECK(scan_state() == WIFI_SCAN_STATE_SCANNING);
}

static void test_runtime_start_after_lost_scan(void)
{
    setup_runtime();
    CHECK(wifi_scan_start() == 0);
    s_fake_tick += WIFI_SCAN_TIMEOUT_MS;
    CHECK(wifi_scan_start() == 0);
    CHECK(s_fake_sta_scan_calls == 2);
    CHECK(scan_state() == WIFI_SCAN_STATE_SCANNING);
}

static void test_runtime_start_rejected_by_sdk_fails(void)
{
    setup_runtime();
    s_fake_sta_scan_result = -1;
    CHECK(wifi_scan_start() == -EAGAIN);
    CHECK(scan_state() == WIFI_SCAN_STATE_FAILED);
    CHECK(s_fake_notify_calls == 1);
    /* A failed scan does not block the next start. */
    s_fake_sta_scan_result = 0;
    CHECK(wifi_scan_start() == 0);
    CHECK(scan_state() == WIFI_SCAN_STATE_SCANNING);
}

static void test_runtime_collect_leaves_out_older_items(void)
{
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len = 0;

    setup_runtime();
    CHECK(wifi_scan_start() == 0);
    fake_add_item("old", 3, 999);
    fake_add_item("new", 3, 1000);
    wifi_scan_collect();
    CHECK(scan_count() == 1);
    CHECK(wifi_scan_get_result(0, buf, sizeof(buf), &len) == 0);
    CHECK(buf[0] == 3 && memcmp(&buf[1], "new", 3) == 0);
}

static void test_runtime_collect_across_tick_wrap(void)
{
    setup_runtime();
    s_fake_tick = UINT32_MAX - 10;
    CHECK(wifi_scan_start() == 0);
    fake_add_item("old", 3, UINT32_MAX - 11);
    fake_add_item("new", 3, 5);
    wifi_scan_collect();
    CHECK(scan_count() == 1);
}

static void test_runtime_collect_negative_ssid_len_is_hidden(void)
{
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len = 0;

    setup_runtime();
    CHECK(wifi_scan_start() == 0);
    fake_add_item(NULL, -1, 1000);
    wifi_scan_collect();
    CHECK(scan_count() == 1);
    CHECK(wifi_scan_get_result(0, buf, sizeof(buf), &len) == 0);
    CHECK(buf[0] == 0);
    CHECK(len == 1 + 3 + WIFI_SCAN_BSSID_LEN + 3);
}

static void test_runtime_channels_are_of_the_last_scan(void)
{
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len = 0;

    setup_runtime();
    fake_add_item("net", 3, 1000);
    wifi_scan_store_channel(s_fake_items[0].bssid, -50, CHANNEL_6_WIDE);
    CHECK(wifi_scan_start() == 0);
    wifi_scan_collect();
    CHECK(wifi_scan_get_result(0, buf, sizeof(buf), &len) == 0);
    CHECK(len == 1 + 3 + 3 + WIFI_SCAN_BSSID_LEN + 3);
    CHECK(buf[13] == 0 && buf[14] == 0 && buf[15] == 0);
}

/* The width in the result of an AP with this BSSID and RSSI, seen in a scan
 * after WIFI_SCAN_MAX_APS APs from -60 dBm (the first) down, one per dB. Sets
 * the width of the weakest of these in *weakest. */
static uint8_t width_when_full(int8_t rssi, uint8_t *weakest)
{
    uint8_t bssid[WIFI_SCAN_BSSID_LEN] = { 0 };
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len = 0;

    setup_runtime();
    CHECK(wifi_scan_start() == 0);
    for (uint8_t i = 0; i < WIFI_SCAN_MAX_APS; i++) {
        bssid[0] = i;
        wifi_scan_store_channel(bssid, (int8_t)(-60 - i), CHANNEL_6_WIDE);
    }
    fake_add_item("weakest", 7, 1000);
    memcpy(s_fake_items[0].bssid, bssid, sizeof(bssid));
    bssid[0] = WIFI_SCAN_MAX_APS;
    wifi_scan_store_channel(bssid, rssi, CHANNEL_6_WIDE);
    fake_add_item("new", 3, 1000);
    memcpy(s_fake_items[1].bssid, bssid, sizeof(bssid));
    wifi_scan_collect();
    CHECK(wifi_scan_get_result(0, buf, sizeof(buf), &len) == 0);
    *weakest = buf[len - 3];
    CHECK(wifi_scan_get_result(1, buf, sizeof(buf), &len) == 0);
    return buf[len - 3];
}

static void test_runtime_channels_keep_the_strongest_when_full(void)
{
    const int8_t weakest_rssi = -60 - (WIFI_SCAN_MAX_APS - 1);
    uint8_t weakest;

    CHECK(width_when_full(weakest_rssi + 1, &weakest) == 40);
    CHECK(weakest == 0);
    CHECK(width_when_full(weakest_rssi, &weakest) == 0);
    CHECK(weakest == 40);
}

static void test_runtime_collect_without_scan_is_ignored(void)
{
    setup_runtime();
    fake_add_item("net", 3, 1000);
    wifi_scan_collect();
    CHECK(s_fake_scan_ap_all_calls == 0);
    CHECK(s_fake_notify_calls == 0);
    CHECK(scan_state() == WIFI_SCAN_STATE_IDLE);

    /* A second done event for a finished scan changes nothing. */
    CHECK(wifi_scan_start() == 0);
    wifi_scan_collect();
    CHECK(s_fake_notify_calls == 2);
    wifi_scan_collect();
    CHECK(s_fake_scan_ap_all_calls == 1);
    CHECK(s_fake_notify_calls == 2);
    CHECK(scan_state() == WIFI_SCAN_STATE_DONE);
}

static void test_runtime_get_rejects_null(void)
{
    uint8_t buf[WIFI_SCAN_RESULT_MAX_BYTES];
    size_t len;

    setup_runtime();
    CHECK(wifi_scan_get_state(NULL) == -EINVAL);
    CHECK(wifi_scan_get_count(NULL) == -EINVAL);
    CHECK(wifi_scan_get_result(0, NULL, sizeof(buf), &len) == -EINVAL);
    CHECK(wifi_scan_get_result(0, buf, sizeof(buf), NULL) == -EINVAL);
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
    test_runtime_init_is_idle();
    test_runtime_scan_flow();
    test_runtime_start_while_scanning_is_busy();
    test_runtime_start_after_lost_scan();
    test_runtime_start_rejected_by_sdk_fails();
    test_runtime_collect_leaves_out_older_items();
    test_runtime_collect_across_tick_wrap();
    test_runtime_collect_negative_ssid_len_is_hidden();
    test_runtime_channels_are_of_the_last_scan();
    test_runtime_channels_keep_the_strongest_when_full();
    test_runtime_collect_without_scan_is_ignored();
    test_runtime_get_rejects_null();

    if (s_failures != 0) {
        printf("%d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("wifi scan tests passed\n");
    return EXIT_SUCCESS;
}

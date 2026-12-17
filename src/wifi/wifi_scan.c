#include "wifi_scan.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "wifi_mgmr_ext.h"

#include "apiservice.h"
#include "consoleservice.h"

/* Guards the scan list and the scan start tick. */
static SemaphoreHandle_t s_scan_lock;
static StaticSemaphore_t s_scan_lock_storage;
static wifi_scan_list_t  s_scan_list;
/* Tick when the running scan was started, to leave out older SDK scan items. */
static TickType_t        s_scan_start_tick;

typedef struct {
    uint8_t        bssid[WIFI_SCAN_BSSID_LEN];
    int8_t         rssi;
    wifi_channel_t channel;
} bssid_channel_t;

/* Guards the channels below. Not s_scan_lock, which is held while the SDK is
 * called: the channels are stored in an SDK task. */
static SemaphoreHandle_t s_channels_lock;
static StaticSemaphore_t s_channels_lock_storage;
static bssid_channel_t   s_channels[WIFI_SCAN_MAX_APS];
static size_t            s_channel_count;

void wifi_scan_list_init(wifi_scan_list_t *list)
{
    memset(list, 0, sizeof(*list));
    list->state = WIFI_SCAN_STATE_IDLE;
}

int32_t wifi_scan_list_begin(wifi_scan_list_t *list, uint32_t now_ms)
{
    if (list->state == WIFI_SCAN_STATE_SCANNING &&
        (uint32_t)(now_ms - list->started_ms) < WIFI_SCAN_TIMEOUT_MS) {
        return -EBUSY;
    }
    list->state = WIFI_SCAN_STATE_SCANNING;
    list->started_ms = now_ms;
    list->count = 0;
    return 0;
}

void wifi_scan_list_add(wifi_scan_list_t *list, const uint8_t *ssid, size_t ssid_len, int8_t rssi,
                        uint8_t channel, uint8_t auth, const uint8_t bssid[WIFI_SCAN_BSSID_LEN],
                        wifi_channel_t wide)
{
    if (list->state != WIFI_SCAN_STATE_SCANNING || list->count >= WIFI_SCAN_MAX_APS) {
        return;
    }
    if (ssid_len > WIFI_SCAN_SSID_MAX_LEN) {
        ssid_len = WIFI_SCAN_SSID_MAX_LEN;
    }
    wifi_scan_ap_t *ap = &list->aps[list->count];
    memset(ap, 0, sizeof(*ap));
    ap->ssid_len = (uint8_t)ssid_len;
    if (ssid_len > 0) {
        memcpy(ap->ssid, ssid, ssid_len);
    }
    ap->rssi = rssi;
    ap->channel = channel;
    ap->auth = auth;
    memcpy(ap->bssid, bssid, WIFI_SCAN_BSSID_LEN);
    ap->wide = wide;
    list->count++;
}

bool wifi_scan_list_finish(wifi_scan_list_t *list)
{
    if (list->state != WIFI_SCAN_STATE_SCANNING) {
        return false;
    }
    list->state = WIFI_SCAN_STATE_DONE;
    return true;
}

bool wifi_scan_list_fail(wifi_scan_list_t *list)
{
    if (list->state != WIFI_SCAN_STATE_SCANNING) {
        return false;
    }
    list->state = WIFI_SCAN_STATE_FAILED;
    list->count = 0;
    return true;
}

int32_t wifi_scan_list_encode(const wifi_scan_list_t *list, size_t index, uint8_t *buf, size_t size,
                              size_t *len)
{
    if (size < WIFI_SCAN_RESULT_MAX_BYTES) {
        return -EINVAL;
    }
    if (list->state != WIFI_SCAN_STATE_DONE) {
        return -EAGAIN;
    }
    if (index >= list->count) {
        return -ERANGE;
    }
    const wifi_scan_ap_t *ap = &list->aps[index];
    size_t n = 0;
    buf[n++] = ap->ssid_len;
    memcpy(&buf[n], ap->ssid, ap->ssid_len);
    n += ap->ssid_len;
    buf[n++] = (uint8_t)ap->rssi;
    buf[n++] = ap->channel;
    buf[n++] = ap->auth;
    memcpy(&buf[n], ap->bssid, WIFI_SCAN_BSSID_LEN);
    n += WIFI_SCAN_BSSID_LEN;
    buf[n++] = ap->wide.width;
    buf[n++] = (uint8_t)(ap->wide.center_freq & 0xff);
    buf[n++] = (uint8_t)(ap->wide.center_freq >> 8);
    *len = n;
    return 0;
}

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

/* The stored channel of this BSSID, NULL if there is none. Called with
 * s_channels_lock held. */
static bssid_channel_t *find_channel(const uint8_t bssid[WIFI_SCAN_BSSID_LEN])
{
    for (size_t i = 0; i < s_channel_count; i++) {
        if (memcmp(s_channels[i].bssid, bssid, WIFI_SCAN_BSSID_LEN) == 0) {
            return &s_channels[i];
        }
    }
    return NULL;
}

/* An entry for a new AP: a free one, else the one of the weakest AP, NULL if
 * the new AP is not stronger. Called with s_channels_lock held. */
static bssid_channel_t *new_channel(int8_t rssi)
{
    if (s_channel_count < WIFI_SCAN_MAX_APS) {
        return &s_channels[s_channel_count++];
    }
    bssid_channel_t *weakest = &s_channels[0];
    for (size_t i = 1; i < s_channel_count; i++) {
        if (s_channels[i].rssi < weakest->rssi) {
            weakest = &s_channels[i];
        }
    }
    return rssi > weakest->rssi ? weakest : NULL;
}

void wifi_scan_store_channel(const uint8_t bssid[WIFI_SCAN_BSSID_LEN], int8_t rssi,
                             wifi_channel_t channel)
{
    xSemaphoreTake(s_channels_lock, portMAX_DELAY);
    bssid_channel_t *entry = find_channel(bssid);
    if (entry == NULL) {
        entry = new_channel(rssi);
    }
    if (entry != NULL) {
        memcpy(entry->bssid, bssid, WIFI_SCAN_BSSID_LEN);
        entry->rssi = rssi;
        entry->channel = channel;
    }
    xSemaphoreGive(s_channels_lock);
}

static wifi_channel_t get_channel(const uint8_t bssid[WIFI_SCAN_BSSID_LEN])
{
    wifi_channel_t channel = { 0 };

    xSemaphoreTake(s_channels_lock, portMAX_DELAY);
    const bssid_channel_t *entry = find_channel(bssid);
    if (entry != NULL) {
        channel = entry->channel;
    }
    xSemaphoreGive(s_channels_lock);
    return channel;
}

int32_t wifi_scan_init(void)
{
    s_channels_lock = xSemaphoreCreateMutexStatic(&s_channels_lock_storage);
    if (s_channels_lock == NULL) {
        CONSOLE_ERROR(WIFI, "Failed to create the scan channel lock");
        return -1;
    }
    s_channel_count = 0;
    s_scan_lock = xSemaphoreCreateMutexStatic(&s_scan_lock_storage);
    if (s_scan_lock == NULL) {
        CONSOLE_ERROR(WIFI, "Failed to create the scan lock");
        return -1;
    }
    wifi_scan_list_init(&s_scan_list);
    return 0;
}

int32_t wifi_scan_start(void)
{
    wifi_mgmr_scan_params_t params = { 0 };
    int32_t err;

    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    err = wifi_scan_list_begin(&s_scan_list, now_ms());
    if (err == 0) {
        s_scan_start_tick = xTaskGetTickCount();
        xSemaphoreTake(s_channels_lock, portMAX_DELAY);
        s_channel_count = 0;
        xSemaphoreGive(s_channels_lock);
        /* Active scan of all channels. The SDK rejects it while another
         * scan runs, for example the scan of an auto-reconnect join. */
        if (wifi_mgmr_sta_scan(&params) != 0) {
            wifi_scan_list_fail(&s_scan_list);
            err = -EAGAIN;
        }
    }
    xSemaphoreGive(s_scan_lock);

    if (err == 0) {
        CONSOLE_INFO(WIFI, "Scanning for networks");
    } else if (err == -EAGAIN) {
        CONSOLE_WARN(WIFI, "Scan not started, the WiFi is busy");
    }
    if (err != -EBUSY) {
        apiservice_notify("wifi.scan_state");
    }
    return err;
}

/* Called with s_scan_lock held, for every item in the SDK scan list. */
static void wifi_scan_add_item(void *env, void *arg, wifi_mgmr_scan_item_t *item)
{
    (void)env;
    (void)arg;
    /* The SDK list also holds items from earlier scans. */
    if ((int32_t)(item->timestamp_lastseen - s_scan_start_tick) < 0) {
        return;
    }
    size_t ssid_len = item->ssid_len < 0 ? 0 : (size_t)item->ssid_len;
    wifi_scan_list_add(&s_scan_list, (const uint8_t *)item->ssid, ssid_len, item->rssi, item->channel,
                       item->auth, item->bssid, get_channel(item->bssid));
}

void wifi_scan_collect(void)
{
    bool changed;
    size_t count;

    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    if (s_scan_list.state == WIFI_SCAN_STATE_SCANNING) {
        wifi_mgmr_scan_ap_all(NULL, NULL, wifi_scan_add_item);
    }
    changed = wifi_scan_list_finish(&s_scan_list);
    count = s_scan_list.count;
    xSemaphoreGive(s_scan_lock);

    if (changed) {
        CONSOLE_INFO(WIFI, "Scan done, %u networks found", (unsigned)count);
        apiservice_notify("wifi.scan_state");
    }
}

int32_t wifi_scan_get_state(uint8_t *state)
{
    if (state == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    *state = s_scan_list.state;
    xSemaphoreGive(s_scan_lock);
    return 0;
}

int32_t wifi_scan_get_count(uint8_t *count)
{
    if (count == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    *count = s_scan_list.state == WIFI_SCAN_STATE_DONE ? (uint8_t)s_scan_list.count : 0;
    xSemaphoreGive(s_scan_lock);
    return 0;
}

int32_t wifi_scan_get_result(size_t index, uint8_t *buf, size_t size, size_t *len)
{
    int32_t err;

    if (buf == NULL || len == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_scan_lock, portMAX_DELAY);
    err = wifi_scan_list_encode(&s_scan_list, index, buf, size, len);
    xSemaphoreGive(s_scan_lock);
    return err;
}

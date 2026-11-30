/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#include "apiservice_notify.h"
#include "apiservice_protocol.h"
#include "apiservice_registry.h"
#include "apiservice_value.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#define BITS_PER_WORD 32u
#define NOTIFY_HEADER_SIZE 2u /* kind and path length */

/* One pending flag per state entry. Set from any task, taken by the API Service task,
 * so every change of a word is made in a critical section. */
static uint32_t s_pending[APISERVICE_NOTIFY_MAX_ENTRIES / BITS_PER_WORD];
/* Index where apiservice_notify_take() starts looking. API Service task only. */
static size_t s_next;
static uint32_t s_ignored;
static uint32_t s_dropped;

static size_t notifiable_count(void)
{
    const size_t count = apiservice_state_entry_count();

    return count < APISERVICE_NOTIFY_MAX_ENTRIES ?
               count : APISERVICE_NOTIFY_MAX_ENTRIES;
}

static void set_flag(size_t index)
{
    taskENTER_CRITICAL();
    s_pending[index / BITS_PER_WORD] |= 1u << (index % BITS_PER_WORD);
    taskEXIT_CRITICAL();
}

bool apiservice_notify_set(const char *path)
{
    const apiservice_state_entry_t *entry;
    size_t index;

    if (path == NULL) {
        s_ignored++;
        return false;
    }
    entry = apiservice_find_state_entry((const uint8_t *)path, strlen(path));
    if (entry == NULL || entry->get_fn == NULL) {
        s_ignored++;
        return false;
    }
    index = apiservice_state_entry_index(entry);
    if (index >= APISERVICE_NOTIFY_MAX_ENTRIES) {
        s_ignored++;
        return false;
    }

    set_flag(index);
    return true;
}

void apiservice_notify_reset(void)
{
    taskENTER_CRITICAL();
    memset(s_pending, 0, sizeof(s_pending));
    taskEXIT_CRITICAL();
    s_next = 0u;
    s_ignored = 0u;
    s_dropped = 0u;
}

bool apiservice_notify_take(size_t *index)
{
    const size_t count = notifiable_count();

    for (size_t i = 0u; i < count; i++) {
        const size_t candidate = (s_next + i) % count;
        const uint32_t bit = 1u << (candidate % BITS_PER_WORD);
        bool taken = false;

        taskENTER_CRITICAL();
        if ((s_pending[candidate / BITS_PER_WORD] & bit) != 0u) {
            s_pending[candidate / BITS_PER_WORD] &= ~bit;
            taken = true;
        }
        taskEXIT_CRITICAL();

        if (taken) {
            *index = candidate;
            s_next = (candidate + 1u) % count;
            return true;
        }
    }
    return false;
}

void apiservice_notify_restore(size_t index)
{
    if (index < notifiable_count()) {
        set_flag(index);
    }
}

bool apiservice_notify_build(size_t index, uint8_t *message,
                                 size_t capacity, size_t *message_len)
{
    const apiservice_state_entry_t *entry = apiservice_state_entry_at(index);
    apiservice_value_t value = {0};
    size_t value_len = 0u;
    uint8_t error_code;

    if (entry == NULL || entry->get_fn == NULL) {
        s_dropped++;
        return false;
    }

    value.type = entry->type;
    error_code = entry->get_fn(entry->ctx, &value);
    if (error_code != 0u) {
        s_dropped++;
        printf("[APISERVICE] NOTIFY %s dropped: get failed with 0x%02x\r\n",
               entry->path, (unsigned int)error_code);
        return false;
    }

    if (capacity < NOTIFY_HEADER_SIZE + entry->path_len ||
        !apiservice_encode_value(
            &value, &message[NOTIFY_HEADER_SIZE + entry->path_len],
            capacity - NOTIFY_HEADER_SIZE - entry->path_len, &value_len)) {
        s_dropped++;
        printf("[APISERVICE] NOTIFY %s dropped: could not be encoded\r\n",
               entry->path);
        return false;
    }

    message[0] = APISERVICE_OP_NOTIFY;
    message[1] = (uint8_t)entry->path_len;
    memcpy(&message[NOTIFY_HEADER_SIZE], entry->path, entry->path_len);
    *message_len = NOTIFY_HEADER_SIZE + entry->path_len + value_len;
    return true;
}

uint32_t apiservice_notify_get_ignored(void)
{
    return s_ignored;
}

uint32_t apiservice_notify_get_dropped(void)
{
    return s_dropped;
}

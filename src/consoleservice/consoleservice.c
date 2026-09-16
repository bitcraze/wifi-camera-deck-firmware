#include "consoleservice.h"

#include <stdlib.h>
#include <string.h>

#if defined(__riscv)
#include "qcc74x_irq.h"
#endif

static const uint8_t s_loss_marker[] = "\r\n[console data lost]\r\n";
static uint8_t s_early_storage[CONSOLESERVICE_EARLY_CAPACITY];
static consoleservice_spool_t s_spool;
static consoleservice_output_ready_fn s_output_ready;
static void *s_output_context;

static size_t retained(const consoleservice_spool_t *spool)
{
    const uint64_t count = spool->write_position - spool->send_position;
    return count > spool->capacity ? spool->capacity : (size_t)count;
}

void consoleservice_init_spool(consoleservice_spool_t *spool,
                               uint8_t *storage,
                               size_t capacity)
{
    if (spool == NULL) {
        return;
    }
    memset(spool, 0, sizeof(*spool));
    spool->storage = storage;
    spool->capacity = capacity;
}

void consoleservice_write_spool(consoleservice_spool_t *spool,
                                const uint8_t *bytes,
                                size_t length)
{
    if (spool == NULL || spool->storage == NULL || spool->capacity == 0u ||
        bytes == NULL || length == 0u) {
        return;
    }

    for (size_t i = 0u; i < length; i++) {
        /*
         * A full ring will overwrite the oldest unsent byte. Advance the read
         * cursor to exclude that byte even though it was never transmitted.
         */
        if ((spool->write_position - spool->send_position) >= spool->capacity) {
            spool->send_position++;
            spool->lost_bytes++;
            /* One marker per episode, until transmission catches up fully. */
            if (!spool->loss_episode) {
                spool->loss_episode = true;
                spool->loss_marker_pending = true;
            }
        }
        spool->storage[spool->write_position % spool->capacity] = bytes[i];
        spool->write_position++;
    }
}

bool consoleservice_migrate_spool(consoleservice_spool_t *spool,
                                  uint8_t *storage,
                                  size_t capacity)
{
    if (spool == NULL || storage == NULL || capacity < retained(spool)) {
        return false;
    }

    const size_t count = retained(spool);
    /* Preserve absolute positions while remapping slots to the new capacity. */
    for (size_t i = 0u; i < count; i++) {
        const uint64_t position = spool->send_position + i;
        storage[position % capacity] = spool->storage[position % spool->capacity];
    }
    spool->storage = storage;
    spool->capacity = capacity;
    return true;
}

size_t consoleservice_peek_spool(const consoleservice_spool_t *spool,
                                 uint8_t *bytes,
                                 size_t capacity,
                                 bool *is_loss_marker)
{
    if (is_loss_marker != NULL) {
        *is_loss_marker = false;
    }
    if (spool == NULL || bytes == NULL || capacity == 0u) {
        return 0u;
    }

    if (spool->loss_marker_pending) {
        /*
         * The marker is synthesized outside the ring and precedes retained
         * data. Leave it pending until transport acceptance is committed.
         */
        const size_t length = sizeof(s_loss_marker) - 1u < capacity
                                  ? sizeof(s_loss_marker) - 1u
                                  : capacity;
        memcpy(bytes, s_loss_marker, length);
        if (is_loss_marker != NULL) {
            *is_loss_marker = true;
        }
        return length;
    }

    const size_t pending = retained(spool);
    const size_t length = pending < capacity ? pending : capacity;
    for (size_t i = 0u; i < length; i++) {
        bytes[i] = spool->storage[(spool->send_position + i) % spool->capacity];
    }
    return length;
}

void consoleservice_commit_spool(consoleservice_spool_t *spool,
                                 size_t length,
                                 bool is_loss_marker)
{
    if (spool == NULL) {
        return;
    }
    if (is_loss_marker) {
        /* The marker consumes no ring bytes; the loss episode may continue. */
        spool->loss_marker_pending = false;
    } else {
        const size_t pending = retained(spool);
        spool->send_position += length < pending ? length : pending;
    }
    if (spool->send_position == spool->write_position &&
        !spool->loss_marker_pending) {
        spool->loss_episode = false;
    }
}

void consoleservice_commit_spool_to_position(consoleservice_spool_t *spool,
                                             uint64_t send_position)
{
    if (spool == NULL) {
        return;
    }
    /* Overflow during TX may already have moved the cursor past this chunk. */
    if (send_position > spool->send_position) {
        spool->send_position = send_position < spool->write_position
                                   ? send_position
                                   : spool->write_position;
    }
    if (spool->send_position == spool->write_position &&
        !spool->loss_marker_pending) {
        spool->loss_episode = false;
    }
}

size_t consoleservice_get_spool_pending_size(const consoleservice_spool_t *spool)
{
    return spool == NULL ? 0u : retained(spool);
}

uint64_t consoleservice_get_spool_lost_bytes(const consoleservice_spool_t *spool)
{
    return spool == NULL ? 0u : spool->lost_bytes;
}

uintptr_t consoleservice_lock_spool(void)
{
#if defined(__riscv)
    return qcc74x_irq_save();
#else
    return 0u;
#endif
}

void consoleservice_unlock_spool(uintptr_t state)
{
#if defined(__riscv)
    qcc74x_irq_restore(state);
#else
    (void)state;
#endif
}

void consoleservice_init(void)
{
    consoleservice_init_spool(&s_spool, s_early_storage, sizeof(s_early_storage));
}

bool consoleservice_promote_spool_to_psram(void)
{
    uint8_t *storage = malloc(CONSOLESERVICE_PSRAM_CAPACITY);
    if (storage == NULL) {
        return false;
    }
    const uintptr_t lock_state = consoleservice_lock_spool();
    const bool migrated = consoleservice_migrate_spool(
        &s_spool, storage, CONSOLESERVICE_PSRAM_CAPACITY);
    consoleservice_unlock_spool(lock_state);
    if (!migrated) {
        free(storage);
        return false;
    }
    return true;
}

consoleservice_spool_t *consoleservice_get_spool(void)
{
    return &s_spool;
}

void consoleservice_set_output_callback(consoleservice_output_ready_fn callback,
                                        void *context)
{
    const uintptr_t lock_state = consoleservice_lock_spool();
    s_output_ready = callback;
    s_output_context = context;
    consoleservice_unlock_spool(lock_state);
    if (callback != NULL) {
        callback(context);
    }
}

/* Strong override for the weak SDK console sink added by our SDK patch. */
void qcc74x_console_write(const uint8_t *bytes, size_t length)
{
    const uintptr_t lock_state = consoleservice_lock_spool();
    consoleservice_write_spool(&s_spool, bytes, length);
    const consoleservice_output_ready_fn callback = s_output_ready;
    void *context = s_output_context;
    consoleservice_unlock_spool(lock_state);
    if (callback != NULL && bytes != NULL && length > 0u) {
        callback(context);
    }
}

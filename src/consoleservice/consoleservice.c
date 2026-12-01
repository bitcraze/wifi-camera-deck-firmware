#include "consoleservice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__riscv)
#include "qcc74x_irq.h"
#include "qcc74x_mtimer.h"
#endif

static const uint8_t s_loss_marker[] = "\r\n[console data lost]\r\n";
static uint8_t s_early_storage[CONSOLESERVICE_EARLY_CAPACITY];
static consoleservice_spool_t s_spool;
static consoleservice_output_ready_fn s_output_ready;
static void *s_output_context;

static size_t pending_byte_count(const consoleservice_spool_t *spool)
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
         * A full spool overwrites the oldest buffered byte. Move send_position
         * past that byte so the sender cannot read the replacement out of order.
         */
        if ((spool->write_position - spool->send_position) >= spool->capacity) {
            spool->send_position++;
            spool->lost_bytes++;
            /* Report loss once, until all buffered output enters the send queue. */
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
    if (spool == NULL || storage == NULL || capacity < pending_byte_count(spool)) {
        return false;
    }

    const size_t count = pending_byte_count(spool);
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
         * Generate the marker before copying more buffered data. Keep the
         * flag set until the send queue accepts the marker.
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

    const size_t pending = pending_byte_count(spool);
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
        /* The marker occupies no spool storage; the loss episode may continue. */
        spool->loss_marker_pending = false;
    } else {
        const size_t pending = pending_byte_count(spool);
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
    /* Writes while the frame waited for queue space may have overwritten this chunk. */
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
    return spool == NULL ? 0u : pending_byte_count(spool);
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

/* Writes bytes to the stdout spool and signals the consumer. */
static void write_console(const uint8_t *bytes, size_t length)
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

/*
 * Strong override for the weak SDK console sink added by our SDK patch.
 * printf() is the debug print: release builds drop its output.
 */
void qcc74x_console_write(const uint8_t *bytes, size_t length)
{
#ifdef CONFIG_CAMERA_DECK_DEBUG
    write_console(bytes, length);
#else
    (void)bytes;
    (void)length;
#endif
}

static const char *const s_tag_names[] = {
    [CONSOLESERVICE_TAG_SYS] = "SYS",
    [CONSOLESERVICE_TAG_CAM] = "CAM",
    [CONSOLESERVICE_TAG_WIFI] = "WIFI",
    [CONSOLESERVICE_TAG_NET] = "NET",
    [CONSOLESERVICE_TAG_STREAM] = "STREAM",
    [CONSOLESERVICE_TAG_API] = "API",
    [CONSOLESERVICE_TAG_UART] = "UART",
    [CONSOLESERVICE_TAG_STATS] = "STATS",
};

/* Appends the result of snprintf() at *length, keeping room for "\r\n". */
static void append_result(size_t *length, int written)
{
    const size_t limit = CONSOLESERVICE_LINE_MAX - 2u;
    if (written > 0) {
        *length += (size_t)written;
    }
    if (*length > limit) {
        *length = limit;
    }
}

size_t consoleservice_format_line(char *line,
                                  uint64_t uptime_us,
                                  consoleservice_level_t level,
                                  consoleservice_tag_t tag,
                                  const char *fmt,
                                  va_list args)
{
    /* One byte more than the line, for the NUL that snprintf() writes. */
    const size_t room = CONSOLESERVICE_LINE_MAX - 2u + 1u;
    const uint64_t uptime_ms = uptime_us / 1000u;
    size_t length = 0u;

    append_result(&length, snprintf(line, room, "[%4lu.%03lu] ",
                                    (unsigned long)(uptime_ms / 1000u),
                                    (unsigned long)(uptime_ms % 1000u)));
    if (tag < CONSOLESERVICE_TAG_NONE) {
        append_result(&length, snprintf(line + length, room - length, "%-6s ",
                                        s_tag_names[tag]));
    }
    if (level == CONSOLESERVICE_LEVEL_WARN) {
        append_result(&length, snprintf(line + length, room - length, "WARN  "));
    } else if (level == CONSOLESERVICE_LEVEL_ERROR) {
        append_result(&length, snprintf(line + length, room - length, "ERROR "));
    }
    append_result(&length, vsnprintf(line + length, room - length, fmt, args));

    line[length++] = '\r';
    line[length++] = '\n';
    return length;
}

static uint64_t uptime_us(void)
{
#if defined(__riscv)
    /* The machine timer runs before the scheduler starts. */
    return qcc74x_mtimer_get_time_us();
#else
    return 0u;
#endif
}

void consoleservice_log(consoleservice_level_t level,
                        consoleservice_tag_t tag,
                        const char *fmt,
                        ...)
{
    char line[CONSOLESERVICE_LINE_MAX + 1u];
    va_list args;

    va_start(args, fmt);
    const size_t length =
        consoleservice_format_line(line, uptime_us(), level, tag, fmt, args);
    va_end(args);
    write_console((const uint8_t *)line, length);
}

#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CONSOLESERVICE_CONTRACT_ID "bitcraze.console"
#define CONSOLESERVICE_CONTRACT_ID_LEN (sizeof(CONSOLESERVICE_CONTRACT_ID) - 1u)
#define CONSOLESERVICE_VERSION_MAJOR 1u
#define CONSOLESERVICE_VERSION_MINOR 0u

#define CONSOLESERVICE_EARLY_CAPACITY 4096u
#define CONSOLESERVICE_PSRAM_CAPACITY (256u * 1024u)

/* Runs in the writer's task or interrupt handler; must only signal, never wait. */
typedef void (*consoleservice_output_ready_fn)(void *context);

/*
 * A spool is a circular buffer of console bytes waiting to enter the UART send
 * queue. Writers append bytes; the sender peeks a copy, then commits it after
 * the queue accepts the complete frame. A commit releases buffered bytes; it
 * does not confirm delivery. A full spool overwrites the oldest buffered bytes.
 * Positions count from initialization; position % capacity selects an array
 * slot. Link resets preserve the spool. Restarting the firmware clears it.
 */
typedef struct consoleservice_spool_t {
    /* Caller-owned array; migration replaces this pointer without freeing it. */
    uint8_t *storage;
    /* Total size of the storage array in bytes. */
    size_t capacity;
    /* First buffered byte; advances when bytes enter the send queue or are lost. */
    uint64_t send_position;
    /* Position at which the next console byte will be written. */
    uint64_t write_position;
    /* Cumulative bytes overwritten before being accepted by the transport. */
    uint64_t lost_bytes;
    /* Overflow has occurred; stays true until a commit leaves no data or marker. */
    bool loss_episode;
    /* The loss marker is waiting for queue acceptance; peek returns it first. */
    bool loss_marker_pending;
} consoleservice_spool_t;

/*
 * Spool operations below do not lock internally. For a shared spool, callers
 * must protect reads and writes, including copies of positions, with
 * consoleservice_lock_spool()/consoleservice_unlock_spool().
 */

/* Initializes an empty spool with caller-owned storage of nonzero capacity. */
void consoleservice_init_spool(consoleservice_spool_t *spool,
                               uint8_t *storage,
                               size_t capacity);
/* Appends bytes, overwriting the oldest unsent bytes if storage is full. */
void consoleservice_write_spool(consoleservice_spool_t *spool,
                                const uint8_t *bytes,
                                size_t length);
/*
 * Moves buffered bytes to caller-owned storage that does not overlap the old array.
 * Positions and loss state are preserved. Returns false for invalid arguments
 * or insufficient capacity; neither buffer is allocated or freed here.
 * The destination capacity must be nonzero.
 */
bool consoleservice_migrate_spool(consoleservice_spool_t *spool,
                                  uint8_t *storage,
                                  size_t capacity);
/*
 * Copies the pending loss marker first, or the oldest buffered bytes if there
 * is no marker. Leaves the spool unchanged. Returns the number of copied bytes
 * and, if supplied, sets is_loss_marker.
 * To transmit a complete marker, provide room for "\r\n[console data lost]\r\n"
 * (excluding its terminating NUL); smaller buffers receive only its prefix.
 */
size_t consoleservice_peek_spool(const consoleservice_spool_t *spool,
                                 uint8_t *bytes,
                                 size_t capacity,
                                 bool *is_loss_marker);
/*
 * Releases an item after the transport accepts it. For a marker, clears the
 * pending flag and ignores length. For data, releases up to length bytes;
 * use this only if send_position cannot have changed since the peek. Otherwise
 * use consoleservice_commit_spool_to_position() with the saved end position.
 */
void consoleservice_commit_spool(consoleservice_spool_t *spool,
                                 size_t length,
                                 bool is_loss_marker);
/*
 * Releases data before the given position after the transport accepts it.
 * For example, pass 20 for a chunk containing positions 10 through 19.
 * Does not move send_position backward or past write_position.
 * Does not clear a pending loss marker.
 */
void consoleservice_commit_spool_to_position(consoleservice_spool_t *spool,
                                             uint64_t send_position);
/* Returns the number of buffered data bytes, excluding the loss marker. */
size_t consoleservice_get_spool_pending_size(
    const consoleservice_spool_t *spool);
/* Cumulative overwrite count, preserved through migration and link resets. */
uint64_t consoleservice_get_spool_lost_bytes(
    const consoleservice_spool_t *spool);

/*
 * Disables interrupts on the deck to protect task and interrupt-handler access.
 * Pass the returned state to unlock to restore the previous interrupt state.
 * Host tests use a no-op implementation and must serialize access themselves.
 */
uintptr_t consoleservice_lock_spool(void);
void consoleservice_unlock_spool(uintptr_t state);

/* Initializes the stdout spool once at boot, before board_init(). */
void consoleservice_init(void);
/*
 * Called once after board_init() initializes malloc(); allocates before locking,
 * then migrates under the lock. Allocation failure leaves the early spool active.
 */
bool consoleservice_promote_spool_to_psram(void);
/* Returns the stdout spool. Do not free it. Lock before reading or changing it. */
consoleservice_spool_t *consoleservice_get_spool(void);

/*
 * Register once when the consumer is ready. Calls the callback immediately so
 * the consumer checks for early output. Keep context valid until firmware reset.
 */
void consoleservice_set_output_callback(consoleservice_output_ready_fn callback,
                                        void *context);

/*
 * Replaces the SDK stdout hook; locks internally for task and interrupt writers.
 * This is where printf() output arrives. It reaches the console only in debug
 * builds (CONFIG_CAMERA_DECK_DEBUG); release builds drop it.
 */
void qcc74x_console_write(const uint8_t *bytes, size_t length);

/*
 * Console lines, printed in all builds. The line format is described in
 * docs/console-prints.md:
 *
 *   [  uptime] TAG    [SEVERITY] Message
 *
 * Use the CONSOLE_INFO(), CONSOLE_WARN() and CONSOLE_ERROR() macros, e.g.
 * CONSOLE_ERROR(CAM, "Camera sensor not detected"). The message has no line
 * ending. printf() is the debug print.
 */
typedef enum {
    CONSOLESERVICE_TAG_SYS,
    CONSOLESERVICE_TAG_CAM,
    CONSOLESERVICE_TAG_WIFI,
    CONSOLESERVICE_TAG_NET,
    CONSOLESERVICE_TAG_STREAM,
    CONSOLESERVICE_TAG_API,
    CONSOLESERVICE_TAG_UART,
    CONSOLESERVICE_TAG_STATS,
    /* The firmware identity line, which has no tag. */
    CONSOLESERVICE_TAG_NONE,
} consoleservice_tag_t;

typedef enum {
    CONSOLESERVICE_LEVEL_INFO,
    CONSOLESERVICE_LEVEL_WARN,
    CONSOLESERVICE_LEVEL_ERROR,
} consoleservice_level_t;

/* Longest line, including the line ending. Longer messages are cut. */
#define CONSOLESERVICE_LINE_MAX 160u

#define CONSOLE_INFO(tag, ...)                                                 \
    consoleservice_log(CONSOLESERVICE_LEVEL_INFO, CONSOLESERVICE_TAG_##tag,     \
                       __VA_ARGS__)
#define CONSOLE_WARN(tag, ...)                                                 \
    consoleservice_log(CONSOLESERVICE_LEVEL_WARN, CONSOLESERVICE_TAG_##tag,     \
                       __VA_ARGS__)
#define CONSOLE_ERROR(tag, ...)                                                \
    consoleservice_log(CONSOLESERVICE_LEVEL_ERROR, CONSOLESERVICE_TAG_##tag,    \
                       __VA_ARGS__)

/*
 * Formats one console line and writes it to the stdout spool in one piece, so
 * lines from different tasks are not mixed. Does not use printf(). Can be
 * called before the scheduler starts, after consoleservice_init().
 */
void consoleservice_log(consoleservice_level_t level,
                        consoleservice_tag_t tag,
                        const char *fmt,
                        ...) __attribute__((format(printf, 3, 4)));

/*
 * Formats one console line into line, at most CONSOLESERVICE_LINE_MAX bytes
 * including "\r\n". Returns the line length, without a terminating NUL.
 * consoleservice_log() uses it; it is separate so host tests can check it.
 */
size_t consoleservice_format_line(char *line,
                                  uint64_t uptime_us,
                                  consoleservice_level_t level,
                                  consoleservice_tag_t tag,
                                  const char *fmt,
                                  va_list args);

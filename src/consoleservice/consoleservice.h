#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CONSOLESERVICE_CONTRACT_ID "bitcraze.console"
#define CONSOLESERVICE_CONTRACT_ID_LEN (sizeof(CONSOLESERVICE_CONTRACT_ID) - 1u)
#define CONSOLESERVICE_VERSION_MAJOR 1u
#define CONSOLESERVICE_VERSION_MINOR 0u

#define CONSOLESERVICE_EARLY_CAPACITY 4096u
#define CONSOLESERVICE_PSRAM_CAPACITY (256u * 1024u)

/* Runs in the writer's task or ISR context; must only signal, never block. */
typedef void (*consoleservice_output_ready_fn)(void *context);

/*
 * Retained, unsent console bytes. Positions count bytes over the firmware boot;
 * position % capacity selects a storage slot. Link resets do not reset the spool.
 * See docs/console-implementation.md for the capture and transmission lifecycle.
 */
typedef struct consoleservice_spool_t {
    /* Caller-owned backing buffer; migration replaces it without freeing it. */
    uint8_t *storage;
    /* Number of bytes available in storage. */
    size_t capacity;
    /* Oldest retained byte: advances on transport acceptance or overwrite by a writer. */
    uint64_t send_position;
    /* Position at which the next console byte will be written. */
    uint64_t write_position;
    /* Cumulative bytes overwritten before being accepted by the transport. */
    uint64_t lost_bytes;
    /* Suppresses further markers until all retained output has been drained. */
    bool loss_episode;
    /* A synthesized marker must be sent before the next retained data chunk. */
    bool loss_marker_pending;
} consoleservice_spool_t;

/*
 * Spool operations below do not lock internally. For a shared spool, callers
 * must serialize access, including reads and snapshots of positions, using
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
 * Copies retained bytes into a distinct, non-overlapping caller-owned buffer.
 * Positions and loss state are preserved. Returns false for invalid arguments
 * or insufficient capacity; neither buffer is allocated or freed here.
 * The destination capacity must be nonzero.
 */
bool consoleservice_migrate_spool(consoleservice_spool_t *spool,
                                  uint8_t *storage,
                                  size_t capacity);
/*
 * Copies the pending loss marker or oldest retained bytes without consuming
 * them. Returns the copied length and, if supplied, sets is_loss_marker.
 * To transmit a complete marker, provide room for "\r\n[console data lost]\r\n"
 * (excluding its terminating NUL); smaller buffers receive only its prefix.
 */
size_t consoleservice_peek_spool(const consoleservice_spool_t *spool,
                                 uint8_t *bytes,
                                 size_t capacity,
                                 bool *is_loss_marker);
/*
 * Marks a peeked item as accepted by the local transport. A marker commit clears the whole
 * pending marker and ignores length. A data commit consumes up to length bytes;
 * use this only if send_position cannot have changed since the peek. Otherwise
 * commit the saved absolute end position with commit_spool_to_position().
 */
void consoleservice_commit_spool(consoleservice_spool_t *spool,
                                 size_t length,
                                 bool is_loss_marker);
/*
 * Commits data through the saved exclusive end position of a transport-accepted chunk.
 * Never moves the cursor backward if overflow has already advanced it, and
 * never advances beyond write_position. Does not acknowledge a loss marker.
 */
void consoleservice_commit_spool_to_position(consoleservice_spool_t *spool,
                                             uint64_t send_position);
/* Retained data bytes, excluding the synthesized loss marker. */
size_t consoleservice_get_spool_pending_size(
    const consoleservice_spool_t *spool);
/* Cumulative overwrite count, preserved through migration and link resets. */
uint64_t consoleservice_get_spool_lost_bytes(
    const consoleservice_spool_t *spool);

/*
 * Disables interrupts on the target to serialize task and ISR spool access.
 * Pass the returned state to unlock to restore the previous interrupt state.
 * Host tests use a no-op implementation and must serialize access themselves.
 */
uintptr_t consoleservice_lock_spool(void);
void consoleservice_unlock_spool(uintptr_t state);

/* Initializes the canonical stdout spool once at boot, before board_init(). */
void consoleservice_init(void);
/*
 * Called once after board_init() initializes malloc(); allocates before locking,
 * then migrates under the lock. Allocation failure leaves the early spool active.
 */
bool consoleservice_promote_spool_to_psram(void);
/* Borrowed boot-lifetime spool; callers must lock before accessing its state. */
consoleservice_spool_t *consoleservice_get_spool(void);

/*
 * Register once when the consumer is ready. Signals immediately after installing
 * the callback so early output cannot be stranded. Context lives for the boot.
 */
void consoleservice_set_output_callback(consoleservice_output_ready_fn callback,
                                        void *context);

/* Strong SDK console sink override; locks internally for task and ISR writers. */
void qcc74x_console_write(const uint8_t *bytes, size_t length);

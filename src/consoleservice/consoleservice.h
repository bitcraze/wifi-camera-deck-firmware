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

typedef struct consoleservice_spool_t {
    uint8_t *storage;
    size_t capacity;
    uint64_t send_position;
    uint64_t write_position;
    uint64_t lost_bytes;
    bool loss_episode;
    bool loss_marker_pending;
} consoleservice_spool_t;

void consoleservice_init_spool(consoleservice_spool_t *spool,
                               uint8_t *storage,
                               size_t capacity);
void consoleservice_write_spool(consoleservice_spool_t *spool,
                                const uint8_t *bytes,
                                size_t length);
bool consoleservice_migrate_spool(consoleservice_spool_t *spool,
                                  uint8_t *storage,
                                  size_t capacity);
size_t consoleservice_peek_spool(const consoleservice_spool_t *spool,
                                 uint8_t *bytes,
                                 size_t capacity,
                                 bool *is_loss_marker);
void consoleservice_commit_spool(consoleservice_spool_t *spool,
                                 size_t length,
                                 bool is_loss_marker);
void consoleservice_commit_spool_to_position(consoleservice_spool_t *spool,
                                             uint64_t send_position);
size_t consoleservice_get_spool_pending_size(
    const consoleservice_spool_t *spool);
uint64_t consoleservice_get_spool_lost_bytes(
    const consoleservice_spool_t *spool);

/* Protects spool access from console writers running in another task or ISR. */
uintptr_t consoleservice_lock_spool(void);
void consoleservice_unlock_spool(uintptr_t state);

/* Canonical firmware stdout sink. Safe to call before board_init(). */
void consoleservice_init(void);
/* Migrates retained output to PSRAM after board_init() initialized malloc(). */
bool consoleservice_promote_spool_to_psram(void);
consoleservice_spool_t *consoleservice_get_spool(void);

/* Strong SDK callout overriding the weak canonical console sink. */
void qcc74x_console_write(const uint8_t *bytes, size_t length);

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

void consoleservice_spool_init(consoleservice_spool_t *spool,
                               uint8_t *storage,
                               size_t capacity);
void consoleservice_spool_write(consoleservice_spool_t *spool,
                                const uint8_t *bytes,
                                size_t length);
bool consoleservice_spool_migrate(consoleservice_spool_t *spool,
                                  uint8_t *storage,
                                  size_t capacity);
size_t consoleservice_spool_peek(const consoleservice_spool_t *spool,
                                 uint8_t *bytes,
                                 size_t capacity,
                                 bool *is_loss_marker);
void consoleservice_spool_commit(consoleservice_spool_t *spool,
                                 size_t length,
                                 bool is_loss_marker);
void consoleservice_spool_commit_to(consoleservice_spool_t *spool,
                                    uint64_t send_position);
size_t consoleservice_spool_pending(const consoleservice_spool_t *spool);
uint64_t consoleservice_spool_lost_bytes(const consoleservice_spool_t *spool);

/* Protects spool access from console writers running in another task or ISR. */
uintptr_t consoleservice_spool_lock(void);
void consoleservice_spool_unlock(uintptr_t state);

/* Canonical firmware stdout sink. Safe to call before board_init(). */
void consoleservice_init_early(void);
/* Migrates retained output to PSRAM after board_init() initialized malloc(). */
bool consoleservice_promote_to_psram(void);
consoleservice_spool_t *consoleservice_get_spool(void);

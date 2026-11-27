/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

/* The pending notifications of the API Service: one flag per state entry, set
 * by apiservice_notify() in apiservice.h through apiservice_notify_set(). The
 * API Service task takes the flags one at a time and builds a NOTIFY message
 * with the current value. The functions below are for apiservice.c and the
 * host tests only. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Entries past this index cannot be notified. */
#define APISERVICE_NOTIFY_MAX_ENTRIES 256u

/**
 * @brief Set the flag of the state entry of path, as described for
 * apiservice_notify() in apiservice.h. Any task, not from an interrupt.
 *
 * @return true if the flag was set. false if path is NULL, not a state, not
 *         readable or past APISERVICE_NOTIFY_MAX_ENTRIES: the path is counted
 *         as ignored.
 */
bool apiservice_notify_set(const char *path);

/**
 * @brief Clear every pending flag and the counters. For a new state entry table.
 */
void apiservice_notify_reset(void);

/**
 * @brief Take the next pending entry and clear its flag.
 *
 * Entries are taken in turn, starting after the entry taken last, so that
 * an entry that changes often cannot keep the others waiting.
 *
 * @param index Out: index of the entry in the state entry table.
 *
 * @return true if an entry was pending.
 */
bool apiservice_notify_take(size_t *index);

/**
 * @brief Set the flag of an entry again, after its NOTIFY could not be handed
 * over. A change made since apiservice_notify_take() is not lost either
 * way: it set the flag too.
 */
void apiservice_notify_restore(size_t index);

/**
 * @brief Build the NOTIFY message of an entry, with its current value.
 *
 * Calls the get function of the entry, so it runs in the API Service task. When
 * the get function fails or the message does not fit in capacity, nothing
 * is built and the notification is counted as dropped.
 *
 * @return true if a message was written to message.
 */
bool apiservice_notify_build(size_t index, uint8_t *message,
                                 size_t capacity, size_t *message_len);

/* Counters, for the host tests and diagnostics. */
uint32_t apiservice_notify_get_ignored(void);
uint32_t apiservice_notify_get_dropped(void);

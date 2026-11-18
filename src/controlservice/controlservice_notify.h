#pragma once

/* The pending notifications of the Control Service: one flag per entry, set
 * by controlservice_notify() in controlservice.h. The control task takes the
 * flags one at a time and builds a NOTIFY message with the current value. The
 * functions below are for the control task and the host tests only. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Entries past this index cannot be notified. */
#define CONTROLSERVICE_NOTIFY_MAX_ENTRIES 256u

/**
 * @brief Clear every pending flag and the counters. For a new entry table.
 */
void controlservice_notify_reset(void);

/**
 * @brief Take the next pending entry and clear its flag.
 *
 * Entries are taken in turn, starting after the entry taken last, so that
 * an entry that changes often cannot keep the others waiting.
 *
 * @param index Out: index of the entry in the table.
 *
 * @return true if an entry was pending.
 */
bool controlservice_notify_take(size_t *index);

/**
 * @brief Set the flag of an entry again, after its NOTIFY could not be handed
 * over. A change made since controlservice_notify_take() is not lost either
 * way: it set the flag too.
 */
void controlservice_notify_restore(size_t index);

/**
 * @brief Build the NOTIFY message of an entry, with its current value.
 *
 * Calls the get function of the entry, so it runs in the control task. When
 * the get function fails or the message does not fit in capacity, nothing
 * is built and the notification is counted as dropped.
 *
 * @return true if a message was written to message.
 */
bool controlservice_notify_build(size_t index, uint8_t *message,
                                 size_t capacity, size_t *message_len);

/* Counters, for the host tests and diagnostics. */
uint32_t controlservice_notify_get_ignored(void);
uint32_t controlservice_notify_get_dropped(void);

/* Wakes the control task. Implemented in controlservice.c; does nothing
 * before the task is started. */
void controlservice_wake_task(void);

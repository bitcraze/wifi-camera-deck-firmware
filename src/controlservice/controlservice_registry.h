#pragma once

#include <stddef.h>
#include <stdint.h>

#include "controlservice_entry.h"

/* Functions shared by the units of the Control Service and its host tests. */

void controlservice_init_registry(const controlservice_entry_t *table,
                                  size_t count);
const controlservice_entry_t *controlservice_find_entry(const uint8_t *path,
                                                        size_t path_len);

/* Number of entries in the table, and the entry at index (NULL when index is
 * not below the count). */
size_t controlservice_entry_count(void);
const controlservice_entry_t *controlservice_entry_at(size_t index);
/* Index of entry in the table. entry must come from the table. */
size_t controlservice_entry_index(const controlservice_entry_t *entry);

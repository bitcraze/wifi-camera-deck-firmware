#pragma once

#include <stddef.h>
#include <stdint.h>

#include "apiservice_entry.h"

/* Functions shared by the units of the API Service and its host tests. */

void apiservice_init_registry(const apiservice_entry_t *table,
                                  size_t count);
const apiservice_entry_t *apiservice_find_entry(const uint8_t *path,
                                                        size_t path_len);

/* Number of entries in the table, and the entry at index (NULL when index is
 * not below the count). */
size_t apiservice_entry_count(void);
const apiservice_entry_t *apiservice_entry_at(size_t index);
/* Index of entry in the table. entry must come from the table. */
size_t apiservice_entry_index(const apiservice_entry_t *entry);

/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "apiservice_entry.h"

/* Functions shared by the units of the API Service and its host tests. */

void apiservice_init_registry(const apiservice_state_entry_t *state_table,
                              size_t state_count,
                              const apiservice_cmd_entry_t *cmd_table,
                              size_t cmd_count,
                              const apiservice_contract_entry_t *contract_table,
                              size_t contract_count);
const apiservice_state_entry_t *apiservice_find_state_entry(
    const uint8_t *path, size_t path_len);
const apiservice_cmd_entry_t *apiservice_find_cmd_entry(const uint8_t *path,
                                                        size_t path_len);

/* Number of entries in the state entry table, and the state entry at index
 * (NULL when index is not below the count). */
size_t apiservice_state_entry_count(void);
const apiservice_state_entry_t *apiservice_state_entry_at(size_t index);
/* Index of entry in the state entry table. entry must come from the table. */
size_t apiservice_state_entry_index(const apiservice_state_entry_t *entry);

/* Number of entries in the contract entry table, and the contract entry at
 * index (NULL when index is not below the count). The table is sorted by
 * namespace. */
size_t apiservice_contract_entry_count(void);
const apiservice_contract_entry_t *apiservice_contract_entry_at(size_t index);

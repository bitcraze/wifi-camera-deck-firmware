/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#include "apiservice_registry.h"

#include <stddef.h>
#include <string.h>

/* The linker places the entries one after the other, aligned to 4. A size
 * that is not a multiple of 4 would leave gaps between them. */
_Static_assert(sizeof(apiservice_state_entry_t) % 4 == 0,
               "apiservice state entry size is not a multiple of its alignment");
_Static_assert(sizeof(apiservice_cmd_entry_t) % 4 == 0,
               "apiservice command entry size is not a multiple of its alignment");

/* The linker script and CMakeLists.txt (24 bytes on the target) and
 * scripts/create-apiservice-toc.py assume six pointer-sized fields.
 * Update them together with apiservice_state_entry_t. */
_Static_assert(sizeof(apiservice_state_entry_t) == 6 * sizeof(void *),
               "apiservice state entry layout changed, update the linker "
               "script, CMakeLists.txt and create-apiservice-toc.py");
_Static_assert(offsetof(apiservice_state_entry_t, type) == 2 * sizeof(void *),
               "apiservice state entry field type moved");
_Static_assert(offsetof(apiservice_state_entry_t, get_fn) == 3 * sizeof(void *),
               "apiservice state entry field get_fn moved");
_Static_assert(offsetof(apiservice_state_entry_t, set_fn) == 4 * sizeof(void *),
               "apiservice state entry field set_fn moved");

/* The linker script and CMakeLists.txt (16 bytes on the target) and
 * scripts/create-apiservice-toc.py assume four pointer-sized fields, with
 * arg_type and result_type in the first two bytes of slot 2.
 * Update them together with apiservice_cmd_entry_t. */
_Static_assert(sizeof(apiservice_cmd_entry_t) == 4 * sizeof(void *),
               "apiservice command entry layout changed, update the linker "
               "script, CMakeLists.txt and create-apiservice-toc.py");
_Static_assert(offsetof(apiservice_cmd_entry_t, arg_type) == 2 * sizeof(void *),
               "apiservice command entry field arg_type moved");
_Static_assert(offsetof(apiservice_cmd_entry_t, result_type) ==
                   2 * sizeof(void *) + 1,
               "apiservice command entry field result_type moved");
_Static_assert(offsetof(apiservice_cmd_entry_t, cmd_fn) == 3 * sizeof(void *),
               "apiservice command entry field cmd_fn moved");

/* The linker script (20 bytes on the target) and
 * scripts/create-apiservice-toc.py assume five pointer-sized fields, with
 * major, minor and flags in the first three bytes of slot 4.
 * Update them together with apiservice_contract_entry_t. */
_Static_assert(sizeof(apiservice_contract_entry_t) % 4 == 0,
               "apiservice contract entry size is not a multiple of its alignment");
_Static_assert(sizeof(apiservice_contract_entry_t) == 5 * sizeof(void *),
               "apiservice contract entry layout changed, update the linker "
               "script, CMakeLists.txt and create-apiservice-toc.py");
_Static_assert(offsetof(apiservice_contract_entry_t, id) == 2 * sizeof(void *),
               "apiservice contract entry field id moved");
_Static_assert(offsetof(apiservice_contract_entry_t, major) == 4 * sizeof(void *),
               "apiservice contract entry field major moved");
_Static_assert(offsetof(apiservice_contract_entry_t, flags) ==
                   4 * sizeof(void *) + 2,
               "apiservice contract entry field flags moved");

static const apiservice_state_entry_t *s_state_table;
static size_t s_state_count;
static const apiservice_cmd_entry_t *s_cmd_table;
static size_t s_cmd_count;
static const apiservice_contract_entry_t *s_contract_table;
static size_t s_contract_count;

void apiservice_init_registry(const apiservice_state_entry_t *state_table,
                              size_t state_count,
                              const apiservice_cmd_entry_t *cmd_table,
                              size_t cmd_count,
                              const apiservice_contract_entry_t *contract_table,
                              size_t contract_count)
{
    s_state_table = state_table;
    s_state_count = state_table == NULL ? 0u : state_count;
    s_cmd_table = cmd_table;
    s_cmd_count = cmd_table == NULL ? 0u : cmd_count;
    s_contract_table = contract_table;
    s_contract_count = contract_table == NULL ? 0u : contract_count;
}

const apiservice_state_entry_t *apiservice_find_state_entry(
    const uint8_t *path, size_t path_len)
{
    for (size_t i = 0u; i < s_state_count; i++) {
        const apiservice_state_entry_t *entry = &s_state_table[i];

        if (entry->path_len == path_len &&
            memcmp(entry->path, path, path_len) == 0) {
            return entry;
        }
    }
    return NULL;
}

const apiservice_cmd_entry_t *apiservice_find_cmd_entry(const uint8_t *path,
                                                        size_t path_len)
{
    for (size_t i = 0u; i < s_cmd_count; i++) {
        const apiservice_cmd_entry_t *entry = &s_cmd_table[i];

        if (entry->path_len == path_len &&
            memcmp(entry->path, path, path_len) == 0) {
            return entry;
        }
    }
    return NULL;
}

size_t apiservice_state_entry_count(void)
{
    return s_state_count;
}

const apiservice_state_entry_t *apiservice_state_entry_at(size_t index)
{
    return index < s_state_count ? &s_state_table[index] : NULL;
}

size_t apiservice_state_entry_index(const apiservice_state_entry_t *entry)
{
    return (size_t)(entry - s_state_table);
}

size_t apiservice_contract_entry_count(void)
{
    return s_contract_count;
}

const apiservice_contract_entry_t *apiservice_contract_entry_at(size_t index)
{
    return index < s_contract_count ? &s_contract_table[index] : NULL;
}

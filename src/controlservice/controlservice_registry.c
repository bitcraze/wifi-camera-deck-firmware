#include "controlservice_registry.h"

#include <stddef.h>
#include <string.h>

/* The linker places the entries one after the other, aligned to 4. A size
 * that is not a multiple of 4 would leave gaps between them. */
_Static_assert(sizeof(controlservice_entry_t) % 4 == 0,
               "controlservice entry size is not a multiple of its alignment");

/* The linker script and CMakeLists.txt (24 bytes on the target) and
 * scripts/create-control-service-toc.py assume six pointer-sized fields.
 * Update them together with controlservice_entry_t. */
_Static_assert(sizeof(controlservice_entry_t) == 6 * sizeof(void *),
               "controlservice entry layout changed, update the linker "
               "script, CMakeLists.txt and create-control-service-toc.py");
_Static_assert(offsetof(controlservice_entry_t, type) == 2 * sizeof(void *),
               "controlservice entry field type moved");
_Static_assert(offsetof(controlservice_entry_t, get_fn) == 3 * sizeof(void *),
               "controlservice entry field get_fn moved");
_Static_assert(offsetof(controlservice_entry_t, set_fn) == 4 * sizeof(void *),
               "controlservice entry field set_fn moved");

static const controlservice_entry_t *s_table;
static size_t s_count;

void controlservice_init_registry(const controlservice_entry_t *table,
                                  size_t count)
{
    s_table = table;
    s_count = table == NULL ? 0u : count;
}

const controlservice_entry_t *controlservice_find_entry(const uint8_t *path,
                                                        size_t path_len)
{
    for (size_t i = 0u; i < s_count; i++) {
        const controlservice_entry_t *entry = &s_table[i];

        if (entry->path_len == path_len &&
            memcmp(entry->path, path, path_len) == 0) {
            return entry;
        }
    }
    return NULL;
}

size_t controlservice_entry_count(void)
{
    return s_count;
}

const controlservice_entry_t *controlservice_entry_at(size_t index)
{
    return index < s_count ? &s_table[index] : NULL;
}

size_t controlservice_entry_index(const controlservice_entry_t *entry)
{
    return (size_t)(entry - s_table);
}

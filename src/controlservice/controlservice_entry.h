#pragma once

/* An entry of the entry table: a path and what can be done with it. The
 * registration macros create the entries, the registry finds them and the
 * GET and SET handlers call their functions. */

#include <stddef.h>
#include <stdint.h>

#include "controlservice_value.h"

/* Return 0 on success, otherwise a CONTROLSERVICE_ERROR_* code. */
typedef uint8_t (*controlservice_get_fn_t)(const void *ctx, controlservice_value_t *out);
typedef uint8_t (*controlservice_set_fn_t)(void *ctx, const controlservice_value_t *in);

typedef struct {
    const char *path;
    size_t path_len;
    uint8_t type;
    controlservice_get_fn_t get_fn;  // NULL if not readable
    controlservice_set_fn_t set_fn;  // NULL if not writable
    void *ctx;                       // passed to get_fn and set_fn
} controlservice_entry_t;

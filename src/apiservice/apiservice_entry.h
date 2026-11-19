#pragma once

/* An entry of the entry table: a path and what can be done with it. The
 * registration macros create the entries, the registry finds them and the
 * GET and SET handlers call their functions. */

#include <stddef.h>
#include <stdint.h>

#include "apiservice_value.h"

/* Return 0 on success, otherwise a APISERVICE_ERROR_* code. */
typedef uint8_t (*apiservice_get_fn_t)(const void *ctx, apiservice_value_t *out);
typedef uint8_t (*apiservice_set_fn_t)(void *ctx, const apiservice_value_t *in);

typedef struct {
    const char *path;
    size_t path_len;
    uint8_t type;
    apiservice_get_fn_t get_fn;  // NULL if not readable
    apiservice_set_fn_t set_fn;  // NULL if not writable
    void *ctx;                       // passed to get_fn and set_fn
} apiservice_entry_t;

/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

/* The entries of the entry tables. A state entry is a path with what can be
 * done with it: GET, SET and NOTIFY. A command entry is a path that is
 * invoked with CMD. A contract entry says which contract the paths under one
 * namespace implement. The registration macros create the entries, the
 * registry finds them and the handlers call their functions. */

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
} apiservice_state_entry_t;

/* Argument type of a command without an argument, and result type of a
 * command that answers OK. It is not a value type code. */
#define APISERVICE_CMD_NONE 0xffu

/* Return 0 on success, otherwise a APISERVICE_ERROR_* code. arg is NULL
 * when the argument type is APISERVICE_CMD_NONE, otherwise it has the
 * argument type. out is NULL when the result type is APISERVICE_CMD_NONE,
 * otherwise out->type is already set to the result type. */
typedef uint8_t (*apiservice_cmd_fn_t)(const apiservice_value_t *arg,
                                       apiservice_value_t *out);

typedef struct {
    const char *path;
    size_t path_len;
    uint8_t arg_type;               // APISERVICE_CMD_NONE if no argument
    uint8_t result_type;            // APISERVICE_CMD_NONE if the answer is OK
    apiservice_cmd_fn_t cmd_fn;
} apiservice_cmd_entry_t;

/* The contract (Schema Module) that the paths under the namespace ns
 * implement: the paths whose first segment is ns. meta.schema_module lists
 * it. */
typedef struct {
    const char *ns;
    size_t ns_len;
    const char *id;
    size_t id_len;
    uint8_t major;
    uint8_t minor;
    uint8_t flags;                  // APISERVICE_TRUSTED_WRITE or 0
} apiservice_contract_entry_t;

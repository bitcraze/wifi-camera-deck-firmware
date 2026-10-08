#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "controlservice_value.h"

#define CONTROLSERVICE_OP_GET 0x01u
#define CONTROLSERVICE_OP_SET 0x02u
#define CONTROLSERVICE_OP_CMD 0x03u

#define CONTROLSERVICE_OP_OK 0x80u
#define CONTROLSERVICE_OP_VALUE 0x81u
#define CONTROLSERVICE_OP_ERROR 0x82u

#define CONTROLSERVICE_ERROR_MALFORMED_MESSAGE 0x01u
#define CONTROLSERVICE_ERROR_UNKNOWN_OPERATION 0x02u
#define CONTROLSERVICE_ERROR_UNKNOWN_PATH 0x03u
#define CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE 0x04u
#define CONTROLSERVICE_ERROR_INVALID_VALUE 0x05u
#define CONTROLSERVICE_ERROR_OPERATION_NOT_SUPPORTED 0x06u
#define CONTROLSERVICE_ERROR_COMMAND_REJECTED 0x07u
#define CONTROLSERVICE_ERROR_BUSY 0x08u
#define CONTROLSERVICE_ERROR_INTERNAL_ERROR 0x09u

#define CONTROLSERVICE_CONTRACT_ID "bitcraze.control"
#define CONTROLSERVICE_CONTRACT_ID_LEN (sizeof(CONTROLSERVICE_CONTRACT_ID) - 1u)
#define CONTROLSERVICE_VERSION_MAJOR 0u
#define CONTROLSERVICE_VERSION_MINOR 0u
#define CONTROLSERVICE_RX_CREDIT 1u

/* The design is described in docs/protocol/control-service-design.md. */

/* Entry macro. Only the registration macros below use it. */
#define CONTROL(path_, type_, get, set, ctx)                                   \
    CONTROL_(path_, type_, get, set, ctx, __COUNTER__)

#define CONTROL_(path_, type_, get, set, ctx, id)                              \
    CONTROL__(path_, type_, get, set, ctx, id)

#define CONTROL__(path_, type_, get, set, ctx_, id)                            \
    _Static_assert(sizeof(path_) > 1, "control path is empty");                \
    _Static_assert(sizeof(path_) - 1 <= UINT8_MAX, "control path too long");   \
    static const controlservice_entry_t s_controlservice_entry_##id            \
        __attribute__((used, aligned(4), section(".controlservice." path_))) = { \
        .path     = path_,                                                     \
        .path_len = sizeof(path_) - 1,                                         \
        .type     = type_,                                                     \
        .get_fn   = get,                                                       \
        .set_fn   = set,                                                       \
        .ctx      = ctx_,                                                      \
    }

#define CONTROLSERVICE_TYPE_OF(var_) _Generic(&(var_),                         \
    bool *:     CONTROLSERVICE_VALUE_TYPE_BOOL,                                \
    uint8_t *:  CONTROLSERVICE_VALUE_TYPE_U8,                                  \
    int8_t *:   CONTROLSERVICE_VALUE_TYPE_I8,                                  \
    uint16_t *: CONTROLSERVICE_VALUE_TYPE_U16,                                 \
    int16_t *:  CONTROLSERVICE_VALUE_TYPE_I16,                                 \
    uint32_t *: CONTROLSERVICE_VALUE_TYPE_U32,                                 \
    int32_t *:  CONTROLSERVICE_VALUE_TYPE_I32)

#define CONTROLSERVICE_VAR_GET_FN_OF(var_) _Generic(&(var_),                   \
    bool *:     controlservice_get_var_bool,                                   \
    uint8_t *:  controlservice_get_var_u8,                                     \
    int8_t *:   controlservice_get_var_i8,                                     \
    uint16_t *: controlservice_get_var_u16,                                    \
    int16_t *:  controlservice_get_var_i16,                                    \
    uint32_t *: controlservice_get_var_u32,                                    \
    int32_t *:  controlservice_get_var_i32)

#define CONTROLSERVICE_VAR_SET_FN_OF(var_) _Generic(&(var_),                   \
    bool *:     controlservice_set_var_bool,                                   \
    uint8_t *:  controlservice_set_var_u8,                                     \
    int8_t *:   controlservice_set_var_i8,                                     \
    uint16_t *: controlservice_set_var_u16,                                    \
    int16_t *:  controlservice_set_var_i16,                                    \
    uint32_t *: controlservice_set_var_u32,                                    \
    int32_t *:  controlservice_set_var_i32)

#define CONTROLSERVICE_RANGE_GET_FN_OF(var_) _Generic(&(var_),                 \
    bool *:     controlservice_get_range_bool,                                 \
    uint8_t *:  controlservice_get_range_u8,                                   \
    int8_t *:   controlservice_get_range_i8,                                   \
    uint16_t *: controlservice_get_range_u16,                                  \
    int16_t *:  controlservice_get_range_i16,                                  \
    uint32_t *: controlservice_get_range_u32,                                  \
    int32_t *:  controlservice_get_range_i32)

#define CONTROLSERVICE_RANGE_SET_FN_OF(var_) _Generic(&(var_),                 \
    bool *:     controlservice_set_range_bool,                                 \
    uint8_t *:  controlservice_set_range_u8,                                   \
    int8_t *:   controlservice_set_range_i8,                                   \
    uint16_t *: controlservice_set_range_u16,                                  \
    int16_t *:  controlservice_set_range_i16,                                  \
    uint32_t *: controlservice_set_range_u32,                                  \
    int32_t *:  controlservice_set_range_i32)

#define CONTROLSERVICE_GET_IF_R(fn)  fn
#define CONTROLSERVICE_GET_IF_W(fn)  NULL
#define CONTROLSERVICE_GET_IF_RW(fn) fn

#define CONTROLSERVICE_SET_IF_R(fn)  NULL
#define CONTROLSERVICE_SET_IF_W(fn)  fn
#define CONTROLSERVICE_SET_IF_RW(fn) fn

/* Registration macros. Use one of these at file scope to register a path. */

/* Get and set functions written for this entry. Pass NULL for a function
 * that the entry does not have. */
#define CONTROL_FN(path_, type_, get, set)                                     \
    CONTROL(path_, type_, get, set, NULL)

/* A plain variable. access is R, W or RW. */
#define CONTROL_VAR(path_, var_, access_)                                      \
    CONTROL(path_, CONTROLSERVICE_TYPE_OF(var_),                               \
               CONTROLSERVICE_GET_IF_##access_(CONTROLSERVICE_VAR_GET_FN_OF(var_)), \
               CONTROLSERVICE_SET_IF_##access_(CONTROLSERVICE_VAR_SET_FN_OF(var_)), \
               &(var_))

/* A variable with a range check on SET. The path is read-write. The cast
 * removes const from the range, because the entry has one ctx for both
 * functions and a set function may write through it. The range functions only
 * read the range. */
#define CONTROL_RANGE(path_, var_, min_, max_)                                 \
    CONTROL_RANGE_(path_, var_, min_, max_, __COUNTER__)

#define CONTROL_RANGE_(path_, var_, min_, max_, id)                            \
    CONTROL_RANGE__(path_, var_, min_, max_, id)

#define CONTROL_RANGE__(path_, var_, min_, max_, id)                           \
    _Static_assert((min_) <= (max_), "range min is greater than max");         \
    static const controlservice_range_t s_controlservice_range_##id = {        \
        .var = &(var_), .min = (min_), .max = (max_),                          \
    };                                                                         \
    CONTROL(path_, CONTROLSERVICE_TYPE_OF(var_),                               \
               CONTROLSERVICE_RANGE_GET_FN_OF(var_),                           \
               CONTROLSERVICE_RANGE_SET_FN_OF(var_),                           \
               (void *)&s_controlservice_range_##id)

/* A variable for development, read-write, under the path debug.<var>. */
#define CONTROL_DEBUG(var_) CONTROL_VAR("debug." #var_, var_, RW)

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

/* ctx of the get and set functions for a variable with a range. */
typedef struct {
    void *var;
    int64_t min;
    int64_t max;
} controlservice_range_t;

/* Pass the entry table that the linker built to the registry. Firmware only. */
void controlservice_init(void);

bool controlservice_handle_request_message(const uint8_t *request,
                                           size_t request_len,
                                           uint8_t *response,
                                           size_t response_capacity,
                                           size_t *response_len);

/* Get function of meta.schema_modules. Returns an empty schema module table. */
uint8_t controlservice_get_meta_schema_modules(const void *ctx,
                                               controlservice_value_t *out);

/* Get and set functions for variables. ctx points to the variable for the
 * var functions and to a controlservice_range_t for the range functions. */
uint8_t controlservice_get_var_bool(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_var_bool(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_var_u8(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_var_u8(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_var_i8(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_var_i8(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_var_u16(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_var_u16(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_var_i16(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_var_i16(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_var_u32(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_var_u32(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_var_i32(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_var_i32(void *ctx, const controlservice_value_t *in);

uint8_t controlservice_get_range_bool(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_range_bool(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_range_u8(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_range_u8(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_range_i8(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_range_i8(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_range_u16(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_range_u16(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_range_i16(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_range_i16(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_range_u32(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_range_u32(void *ctx, const controlservice_value_t *in);
uint8_t controlservice_get_range_i32(const void *ctx, controlservice_value_t *out);
uint8_t controlservice_set_range_i32(void *ctx, const controlservice_value_t *in);

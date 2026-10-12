#pragma once

/* Implementation details of the registration macros of controlservice.h.
 * Do not include this file and do not use its contents directly: include
 * controlservice.h and use CONTROL_FN, CONTROL_VAR, CONTROL_RANGE or
 * CONTROL_DEBUG. The contents are in a header only because the registration
 * macros expand in the file that uses them. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "controlservice_value.h"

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

/* Entry macro. Only the registration macros use it. */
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

/* The cast removes const from the range, because the entry has one ctx for
 * both functions and a set function may write through it. The range functions
 * only read the range. */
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

/* Get function of meta.schema_modules. */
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

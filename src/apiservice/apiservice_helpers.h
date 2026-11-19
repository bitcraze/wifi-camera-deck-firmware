#pragma once

/* Implementation details of the registration macros of apiservice.h:
 * what the macros expand to and the helper functions they refer to.
 * Do not include this file and do not use its contents directly: include
 * apiservice.h and use APISERVICE_FN, APISERVICE_VAR, APISERVICE_RANGE or
 * APISERVICE_DEBUG. The macros are in a header only because the registration
 * macros expand in the file that uses them. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "apiservice_entry.h"
#include "apiservice_value.h"

/* ctx of the get and set functions for a variable with a range. */
typedef struct {
    void *var;
    int64_t min;
    int64_t max;
} apiservice_range_t;

/* Get and set functions for variables. ctx points to the variable for the
 * var functions and to a apiservice_range_t for the range functions. */
uint8_t apiservice_get_var_bool(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_bool(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_u8(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_u8(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_i8(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_i8(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_u16(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_u16(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_i16(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_i16(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_u32(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_u32(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_i32(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_i32(void *ctx, const apiservice_value_t *in);

uint8_t apiservice_get_range_bool(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_bool(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_u8(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_u8(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_i8(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_i8(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_u16(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_u16(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_i16(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_i16(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_u32(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_u32(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_i32(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_i32(void *ctx, const apiservice_value_t *in);

/* Entry macro. Only the registration macros use it. */
#define APISERVICE(path_, type_, get, set, ctx)                                   \
    APISERVICE_(path_, type_, get, set, ctx, __COUNTER__)

#define APISERVICE_(path_, type_, get, set, ctx, id)                              \
    APISERVICE__(path_, type_, get, set, ctx, id)

#define APISERVICE__(path_, type_, get, set, ctx_, id)                            \
    _Static_assert(sizeof(path_) > 1, "API Service path is empty");                \
    _Static_assert(sizeof(path_) - 1 <= UINT8_MAX, "API Service path too long");   \
    static const apiservice_entry_t s_apiservice_entry_##id            \
        __attribute__((used, aligned(4), section(".apiservice." path_))) = { \
        .path     = path_,                                                     \
        .path_len = sizeof(path_) - 1,                                         \
        .type     = type_,                                                     \
        .get_fn   = get,                                                       \
        .set_fn   = set,                                                       \
        .ctx      = ctx_,                                                      \
    }

#define APISERVICE_TYPE_OF(var_) _Generic(&(var_),                         \
    bool *:     APISERVICE_VALUE_TYPE_BOOL,                                \
    uint8_t *:  APISERVICE_VALUE_TYPE_U8,                                  \
    int8_t *:   APISERVICE_VALUE_TYPE_I8,                                  \
    uint16_t *: APISERVICE_VALUE_TYPE_U16,                                 \
    int16_t *:  APISERVICE_VALUE_TYPE_I16,                                 \
    uint32_t *: APISERVICE_VALUE_TYPE_U32,                                 \
    int32_t *:  APISERVICE_VALUE_TYPE_I32)

#define APISERVICE_VAR_GET_FN_OF(var_) _Generic(&(var_),                   \
    bool *:     apiservice_get_var_bool,                                   \
    uint8_t *:  apiservice_get_var_u8,                                     \
    int8_t *:   apiservice_get_var_i8,                                     \
    uint16_t *: apiservice_get_var_u16,                                    \
    int16_t *:  apiservice_get_var_i16,                                    \
    uint32_t *: apiservice_get_var_u32,                                    \
    int32_t *:  apiservice_get_var_i32)

#define APISERVICE_VAR_SET_FN_OF(var_) _Generic(&(var_),                   \
    bool *:     apiservice_set_var_bool,                                   \
    uint8_t *:  apiservice_set_var_u8,                                     \
    int8_t *:   apiservice_set_var_i8,                                     \
    uint16_t *: apiservice_set_var_u16,                                    \
    int16_t *:  apiservice_set_var_i16,                                    \
    uint32_t *: apiservice_set_var_u32,                                    \
    int32_t *:  apiservice_set_var_i32)

#define APISERVICE_RANGE_GET_FN_OF(var_) _Generic(&(var_),                 \
    bool *:     apiservice_get_range_bool,                                 \
    uint8_t *:  apiservice_get_range_u8,                                   \
    int8_t *:   apiservice_get_range_i8,                                   \
    uint16_t *: apiservice_get_range_u16,                                  \
    int16_t *:  apiservice_get_range_i16,                                  \
    uint32_t *: apiservice_get_range_u32,                                  \
    int32_t *:  apiservice_get_range_i32)

#define APISERVICE_RANGE_SET_FN_OF(var_) _Generic(&(var_),                 \
    bool *:     apiservice_set_range_bool,                                 \
    uint8_t *:  apiservice_set_range_u8,                                   \
    int8_t *:   apiservice_set_range_i8,                                   \
    uint16_t *: apiservice_set_range_u16,                                  \
    int16_t *:  apiservice_set_range_i16,                                  \
    uint32_t *: apiservice_set_range_u32,                                  \
    int32_t *:  apiservice_set_range_i32)

#define APISERVICE_GET_IF_R(fn)  fn
#define APISERVICE_GET_IF_W(fn)  NULL
#define APISERVICE_GET_IF_RW(fn) fn

#define APISERVICE_SET_IF_R(fn)  NULL
#define APISERVICE_SET_IF_W(fn)  fn
#define APISERVICE_SET_IF_RW(fn) fn

/* The cast removes const from the range, because the entry has one ctx for
 * both functions and a set function may write through it. The range functions
 * only read the range. */
#define APISERVICE_RANGE_(path_, var_, min_, max_, id)                            \
    APISERVICE_RANGE__(path_, var_, min_, max_, id)

#define APISERVICE_RANGE__(path_, var_, min_, max_, id)                           \
    _Static_assert((min_) <= (max_), "range min is greater than max");         \
    static const apiservice_range_t s_apiservice_range_##id = {        \
        .var = &(var_), .min = (min_), .max = (max_),                          \
    };                                                                         \
    APISERVICE(path_, APISERVICE_TYPE_OF(var_),                               \
               APISERVICE_RANGE_GET_FN_OF(var_),                           \
               APISERVICE_RANGE_SET_FN_OF(var_),                           \
               (void *)&s_apiservice_range_##id)

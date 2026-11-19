#pragma once

/* Implementation details of the registration macros of apiservice.h:
 * what the macros expand to and the helper functions they refer to.
 * Do not include this file and do not use its contents directly: include
 * apiservice.h and use APISERVICE_FN, APISERVICE_VAR, APISERVICE_RANGE,
 * APISERVICE_STRING, APISERVICE_BYTES or APISERVICE_DEBUG. The macros are in a header only because the registration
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

/* ctx of the get and set functions for a string or bytes buffer. */
typedef struct {
    void *buf;       // the array
    size_t capacity; // size of the array in bytes
    uint8_t *len;    // bytes: number of bytes in use. string: NULL
} apiservice_buffer_t;

/* Get and set functions for variables. ctx points to the variable for the
 * var functions and to a apiservice_range_t for the range functions.
 * The 64-bit functions copy the value inside a critical section. */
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
uint8_t apiservice_get_var_u64(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_u64(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_i64(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_i64(void *ctx, const apiservice_value_t *in);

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
/* No range functions for u64: int64_t cannot hold all its limits. */
uint8_t apiservice_get_range_i64(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_i64(void *ctx, const apiservice_value_t *in);

/* Get and set functions for a string or bytes buffer. ctx points to a
 * apiservice_buffer_t. They copy the value inside a critical section. The
 * get functions copy it into one buffer shared by all entries and point the
 * value at that buffer. */
uint8_t apiservice_get_string(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_string(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_bytes(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_bytes(void *ctx, const apiservice_value_t *in);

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
    int32_t *:  APISERVICE_VALUE_TYPE_I32,                                 \
    uint64_t *: APISERVICE_VALUE_TYPE_U64,                                 \
    int64_t *:  APISERVICE_VALUE_TYPE_I64)

#define APISERVICE_VAR_GET_FN_OF(var_) _Generic(&(var_),                   \
    bool *:     apiservice_get_var_bool,                                   \
    uint8_t *:  apiservice_get_var_u8,                                     \
    int8_t *:   apiservice_get_var_i8,                                     \
    uint16_t *: apiservice_get_var_u16,                                    \
    int16_t *:  apiservice_get_var_i16,                                    \
    uint32_t *: apiservice_get_var_u32,                                    \
    int32_t *:  apiservice_get_var_i32,                                   \
    uint64_t *: apiservice_get_var_u64,                                   \
    int64_t *:  apiservice_get_var_i64)

#define APISERVICE_VAR_SET_FN_OF(var_) _Generic(&(var_),                   \
    bool *:     apiservice_set_var_bool,                                   \
    uint8_t *:  apiservice_set_var_u8,                                     \
    int8_t *:   apiservice_set_var_i8,                                     \
    uint16_t *: apiservice_set_var_u16,                                    \
    int16_t *:  apiservice_set_var_i16,                                    \
    uint32_t *: apiservice_set_var_u32,                                    \
    int32_t *:  apiservice_set_var_i32,                                   \
    uint64_t *: apiservice_set_var_u64,                                   \
    int64_t *:  apiservice_set_var_i64)

/* The range tables have no uint64_t line, so APISERVICE_RANGE with a
 * uint64_t variable fails to compile. */
#define APISERVICE_RANGE_GET_FN_OF(var_) _Generic(&(var_),                 \
    bool *:     apiservice_get_range_bool,                                 \
    uint8_t *:  apiservice_get_range_u8,                                   \
    int8_t *:   apiservice_get_range_i8,                                   \
    uint16_t *: apiservice_get_range_u16,                                  \
    int16_t *:  apiservice_get_range_i16,                                  \
    uint32_t *: apiservice_get_range_u32,                                  \
    int32_t *:  apiservice_get_range_i32,                                 \
    int64_t *:  apiservice_get_range_i64)

#define APISERVICE_RANGE_SET_FN_OF(var_) _Generic(&(var_),                 \
    bool *:     apiservice_set_range_bool,                                 \
    uint8_t *:  apiservice_set_range_u8,                                   \
    int8_t *:   apiservice_set_range_i8,                                   \
    uint16_t *: apiservice_set_range_u16,                                  \
    int16_t *:  apiservice_set_range_i16,                                  \
    uint32_t *: apiservice_set_range_u32,                                  \
    int32_t *:  apiservice_set_range_i32,                                 \
    int64_t *:  apiservice_set_range_i64)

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

/* The checks select on &buf: for an array of N elements of the right type
 * it is a pointer to that array type, for a pointer or another element type
 * it is not. The cast removes const from the descriptor, as for the range. */
#define APISERVICE_STRING_(path_, buf_, access_, id)                              \
    APISERVICE_STRING__(path_, buf_, access_, id)

#define APISERVICE_STRING__(path_, buf_, access_, id)                             \
    _Static_assert(_Generic(&(buf_), char (*)[sizeof(buf_)]: 1, default: 0),   \
                   "APISERVICE_STRING needs a char array, not a pointer");     \
    _Static_assert(sizeof(buf_) <= UINT8_MAX + 1u,                             \
                   "APISERVICE_STRING array is larger than 256 bytes");        \
    static const apiservice_buffer_t s_apiservice_buffer_##id = {              \
        .buf = (buf_), .capacity = sizeof(buf_), .len = NULL,                  \
    };                                                                         \
    APISERVICE(path_, APISERVICE_VALUE_TYPE_STRING,                            \
               APISERVICE_GET_IF_##access_(apiservice_get_string),             \
               APISERVICE_SET_IF_##access_(apiservice_set_string),             \
               (void *)&s_apiservice_buffer_##id)

#define APISERVICE_BYTES_(path_, buf_, len_, access_, id)                         \
    APISERVICE_BYTES__(path_, buf_, len_, access_, id)

#define APISERVICE_BYTES__(path_, buf_, len_, access_, id)                        \
    _Static_assert(_Generic(&(buf_), uint8_t (*)[sizeof(buf_)]: 1, default: 0),\
                   "APISERVICE_BYTES needs a uint8_t array, not a pointer");   \
    _Static_assert(sizeof(buf_) <= UINT8_MAX,                                  \
                   "APISERVICE_BYTES array is larger than 255 bytes");         \
    _Static_assert(_Generic(&(len_), uint8_t *: 1, default: 0),                \
                   "APISERVICE_BYTES length variable is not a uint8_t");       \
    static const apiservice_buffer_t s_apiservice_buffer_##id = {              \
        .buf = (buf_), .capacity = sizeof(buf_), .len = &(len_),               \
    };                                                                         \
    APISERVICE(path_, APISERVICE_VALUE_TYPE_BYTES,                             \
               APISERVICE_GET_IF_##access_(apiservice_get_bytes),              \
               APISERVICE_SET_IF_##access_(apiservice_set_bytes),              \
               (void *)&s_apiservice_buffer_##id)

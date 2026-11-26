/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#include "apiservice_helpers.h"
#include "apiservice.h"
#include "apiservice_protocol.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

/* Holds the value that a string or bytes get function hands out. Only the
 * API Service task calls get functions, one at a time, and the handler copies
 * the value into the message before the next call, so one buffer serves all
 * entries. */
static uint8_t s_get_buffer[UINT8_MAX + 1u];

/* One get and one set function per value type, written out so that each can
 * be read and stepped through. They only differ in the type. */

/* Plain variable: ctx points to the variable. */

uint8_t apiservice_get_var_bool(const void *ctx, apiservice_value_t *out)
{
    const bool *var = ctx;

    out->b = *var;
    return 0;
}

uint8_t apiservice_set_var_bool(void *ctx, const apiservice_value_t *in)
{
    bool *var = ctx;

    *var = in->b;
    return 0;
}

uint8_t apiservice_get_var_u8(const void *ctx, apiservice_value_t *out)
{
    const uint8_t *var = ctx;

    out->u8 = *var;
    return 0;
}

uint8_t apiservice_set_var_u8(void *ctx, const apiservice_value_t *in)
{
    uint8_t *var = ctx;

    *var = in->u8;
    return 0;
}

uint8_t apiservice_get_var_i8(const void *ctx, apiservice_value_t *out)
{
    const int8_t *var = ctx;

    out->i8 = *var;
    return 0;
}

uint8_t apiservice_set_var_i8(void *ctx, const apiservice_value_t *in)
{
    int8_t *var = ctx;

    *var = in->i8;
    return 0;
}

uint8_t apiservice_get_var_u16(const void *ctx, apiservice_value_t *out)
{
    const uint16_t *var = ctx;

    out->u16 = *var;
    return 0;
}

uint8_t apiservice_set_var_u16(void *ctx, const apiservice_value_t *in)
{
    uint16_t *var = ctx;

    *var = in->u16;
    return 0;
}

uint8_t apiservice_get_var_i16(const void *ctx, apiservice_value_t *out)
{
    const int16_t *var = ctx;

    out->i16 = *var;
    return 0;
}

uint8_t apiservice_set_var_i16(void *ctx, const apiservice_value_t *in)
{
    int16_t *var = ctx;

    *var = in->i16;
    return 0;
}

uint8_t apiservice_get_var_u32(const void *ctx, apiservice_value_t *out)
{
    const uint32_t *var = ctx;

    out->u32 = *var;
    return 0;
}

uint8_t apiservice_set_var_u32(void *ctx, const apiservice_value_t *in)
{
    uint32_t *var = ctx;

    *var = in->u32;
    return 0;
}

uint8_t apiservice_get_var_i32(const void *ctx, apiservice_value_t *out)
{
    const int32_t *var = ctx;

    out->i32 = *var;
    return 0;
}

uint8_t apiservice_set_var_i32(void *ctx, const apiservice_value_t *in)
{
    int32_t *var = ctx;

    *var = in->i32;
    return 0;
}

/* 64-bit values take two accesses, so they are copied inside a critical
 * section, which the owner of the variable also takes. */

uint8_t apiservice_get_var_u64(const void *ctx, apiservice_value_t *out)
{
    const uint64_t *var = ctx;

    taskENTER_CRITICAL();
    out->u64 = *var;
    taskEXIT_CRITICAL();
    return 0;
}

uint8_t apiservice_set_var_u64(void *ctx, const apiservice_value_t *in)
{
    uint64_t *var = ctx;

    taskENTER_CRITICAL();
    *var = in->u64;
    taskEXIT_CRITICAL();
    return 0;
}

uint8_t apiservice_get_var_i64(const void *ctx, apiservice_value_t *out)
{
    const int64_t *var = ctx;

    taskENTER_CRITICAL();
    out->i64 = *var;
    taskEXIT_CRITICAL();
    return 0;
}

uint8_t apiservice_set_var_i64(void *ctx, const apiservice_value_t *in)
{
    int64_t *var = ctx;

    taskENTER_CRITICAL();
    *var = in->i64;
    taskEXIT_CRITICAL();
    return 0;
}

/* Variable with a range: ctx points to a apiservice_range_t. */

/* Say which limit value is outside of, as the detail of the error. */
static uint8_t out_of_range(int64_t value, const apiservice_range_t *range)
{
    if (value < range->min) {
        apiservice_error_detail("%lld < min %lld", (long long)value,
                                    (long long)range->min);
    } else {
        apiservice_error_detail("%lld > max %lld", (long long)value,
                                    (long long)range->max);
    }
    return APISERVICE_ERROR_INVALID_VALUE;
}

uint8_t apiservice_get_range_bool(const void *ctx, apiservice_value_t *out)
{
    const apiservice_range_t *range = ctx;
    const bool *var = range->var;

    out->b = *var;
    return 0;
}

uint8_t apiservice_set_range_bool(void *ctx, const apiservice_value_t *in)
{
    const apiservice_range_t *range = ctx;
    bool *var = range->var;

    if (in->b < range->min || in->b > range->max) {
        return out_of_range(in->b, range);
    }
    *var = in->b;
    return 0;
}

uint8_t apiservice_get_range_u8(const void *ctx, apiservice_value_t *out)
{
    const apiservice_range_t *range = ctx;
    const uint8_t *var = range->var;

    out->u8 = *var;
    return 0;
}

uint8_t apiservice_set_range_u8(void *ctx, const apiservice_value_t *in)
{
    const apiservice_range_t *range = ctx;
    uint8_t *var = range->var;

    if (in->u8 < range->min || in->u8 > range->max) {
        return out_of_range(in->u8, range);
    }
    *var = in->u8;
    return 0;
}

uint8_t apiservice_get_range_i8(const void *ctx, apiservice_value_t *out)
{
    const apiservice_range_t *range = ctx;
    const int8_t *var = range->var;

    out->i8 = *var;
    return 0;
}

uint8_t apiservice_set_range_i8(void *ctx, const apiservice_value_t *in)
{
    const apiservice_range_t *range = ctx;
    int8_t *var = range->var;

    if (in->i8 < range->min || in->i8 > range->max) {
        return out_of_range(in->i8, range);
    }
    *var = in->i8;
    return 0;
}

uint8_t apiservice_get_range_u16(const void *ctx, apiservice_value_t *out)
{
    const apiservice_range_t *range = ctx;
    const uint16_t *var = range->var;

    out->u16 = *var;
    return 0;
}

uint8_t apiservice_set_range_u16(void *ctx, const apiservice_value_t *in)
{
    const apiservice_range_t *range = ctx;
    uint16_t *var = range->var;

    if (in->u16 < range->min || in->u16 > range->max) {
        return out_of_range(in->u16, range);
    }
    *var = in->u16;
    return 0;
}

uint8_t apiservice_get_range_i16(const void *ctx, apiservice_value_t *out)
{
    const apiservice_range_t *range = ctx;
    const int16_t *var = range->var;

    out->i16 = *var;
    return 0;
}

uint8_t apiservice_set_range_i16(void *ctx, const apiservice_value_t *in)
{
    const apiservice_range_t *range = ctx;
    int16_t *var = range->var;

    if (in->i16 < range->min || in->i16 > range->max) {
        return out_of_range(in->i16, range);
    }
    *var = in->i16;
    return 0;
}

uint8_t apiservice_get_range_u32(const void *ctx, apiservice_value_t *out)
{
    const apiservice_range_t *range = ctx;
    const uint32_t *var = range->var;

    out->u32 = *var;
    return 0;
}

uint8_t apiservice_set_range_u32(void *ctx, const apiservice_value_t *in)
{
    const apiservice_range_t *range = ctx;
    uint32_t *var = range->var;

    if (in->u32 < range->min || in->u32 > range->max) {
        return out_of_range(in->u32, range);
    }
    *var = in->u32;
    return 0;
}

uint8_t apiservice_get_range_i32(const void *ctx, apiservice_value_t *out)
{
    const apiservice_range_t *range = ctx;
    const int32_t *var = range->var;

    out->i32 = *var;
    return 0;
}

uint8_t apiservice_set_range_i32(void *ctx, const apiservice_value_t *in)
{
    const apiservice_range_t *range = ctx;
    int32_t *var = range->var;

    if (in->i32 < range->min || in->i32 > range->max) {
        return out_of_range(in->i32, range);
    }
    *var = in->i32;
    return 0;
}

uint8_t apiservice_get_range_i64(const void *ctx, apiservice_value_t *out)
{
    const apiservice_range_t *range = ctx;
    const int64_t *var = range->var;

    taskENTER_CRITICAL();
    out->i64 = *var;
    taskEXIT_CRITICAL();
    return 0;
}

uint8_t apiservice_set_range_i64(void *ctx, const apiservice_value_t *in)
{
    const apiservice_range_t *range = ctx;
    int64_t *var = range->var;

    if (in->i64 < range->min || in->i64 > range->max) {
        return out_of_range(in->i64, range);
    }
    taskENTER_CRITICAL();
    *var = in->i64;
    taskEXIT_CRITICAL();
    return 0;
}

/* String and bytes buffer: ctx points to a apiservice_buffer_t. The value is
 * copied inside a critical section, which the owner also takes. Error details
 * are given outside of it, since formatting them takes long. */

/* Say that a SET value does not fit, as the detail of the error. */
static uint8_t too_long(size_t len, size_t max)
{
    apiservice_error_detail("length %u > max %u", (unsigned int)len,
                            (unsigned int)max);
    return APISERVICE_ERROR_INVALID_VALUE;
}

uint8_t apiservice_get_string(const void *ctx, apiservice_value_t *out)
{
    const apiservice_buffer_t *buffer = ctx;
    const char *nul;
    size_t len;

    taskENTER_CRITICAL();
    nul = memchr(buffer->buf, '\0', buffer->capacity);
    len = (nul == NULL) ? buffer->capacity : (size_t)(nul - (const char *)buffer->buf);
    memcpy(s_get_buffer, buffer->buf, len);
    taskEXIT_CRITICAL();

    out->len = len;
    out->data = s_get_buffer;
    return 0;
}

uint8_t apiservice_set_string(void *ctx, const apiservice_value_t *in)
{
    const apiservice_buffer_t *buffer = ctx;
    char *buf = buffer->buf;

    /* One byte of the array is kept for the NUL. */
    if (in->len > buffer->capacity - 1u) {
        return too_long(in->len, buffer->capacity - 1u);
    }
    taskENTER_CRITICAL();
    memcpy(buf, in->data, in->len);
    buf[in->len] = '\0';
    taskEXIT_CRITICAL();
    return 0;
}

uint8_t apiservice_get_bytes(const void *ctx, apiservice_value_t *out)
{
    const apiservice_buffer_t *buffer = ctx;
    uint8_t len;

    taskENTER_CRITICAL();
    len = *buffer->len;
    if (len <= buffer->capacity) {
        memcpy(s_get_buffer, buffer->buf, len);
    }
    taskEXIT_CRITICAL();

    /* A length beyond the array is a fault in the code of the owner. */
    if (len > buffer->capacity) {
        apiservice_error_detail("length %u > capacity %u", (unsigned int)len,
                                (unsigned int)buffer->capacity);
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    out->len = len;
    out->data = s_get_buffer;
    return 0;
}

uint8_t apiservice_set_bytes(void *ctx, const apiservice_value_t *in)
{
    const apiservice_buffer_t *buffer = ctx;

    if (in->len > buffer->capacity) {
        return too_long(in->len, buffer->capacity);
    }
    taskENTER_CRITICAL();
    memcpy(buffer->buf, in->data, in->len);
    *buffer->len = (uint8_t)in->len;
    taskEXIT_CRITICAL();
    return 0;
}

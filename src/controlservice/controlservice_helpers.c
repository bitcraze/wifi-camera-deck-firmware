#include "controlservice_helpers.h"
#include "controlservice.h"
#include "controlservice_protocol.h"

/* One get and one set function per value type, written out so that each can
 * be read and stepped through. They only differ in the type. */

/* Plain variable: ctx points to the variable. */

uint8_t controlservice_get_var_bool(const void *ctx, controlservice_value_t *out)
{
    const bool *var = ctx;

    out->b = *var;
    return 0;
}

uint8_t controlservice_set_var_bool(void *ctx, const controlservice_value_t *in)
{
    bool *var = ctx;

    *var = in->b;
    return 0;
}

uint8_t controlservice_get_var_u8(const void *ctx, controlservice_value_t *out)
{
    const uint8_t *var = ctx;

    out->u8 = *var;
    return 0;
}

uint8_t controlservice_set_var_u8(void *ctx, const controlservice_value_t *in)
{
    uint8_t *var = ctx;

    *var = in->u8;
    return 0;
}

uint8_t controlservice_get_var_i8(const void *ctx, controlservice_value_t *out)
{
    const int8_t *var = ctx;

    out->i8 = *var;
    return 0;
}

uint8_t controlservice_set_var_i8(void *ctx, const controlservice_value_t *in)
{
    int8_t *var = ctx;

    *var = in->i8;
    return 0;
}

uint8_t controlservice_get_var_u16(const void *ctx, controlservice_value_t *out)
{
    const uint16_t *var = ctx;

    out->u16 = *var;
    return 0;
}

uint8_t controlservice_set_var_u16(void *ctx, const controlservice_value_t *in)
{
    uint16_t *var = ctx;

    *var = in->u16;
    return 0;
}

uint8_t controlservice_get_var_i16(const void *ctx, controlservice_value_t *out)
{
    const int16_t *var = ctx;

    out->i16 = *var;
    return 0;
}

uint8_t controlservice_set_var_i16(void *ctx, const controlservice_value_t *in)
{
    int16_t *var = ctx;

    *var = in->i16;
    return 0;
}

uint8_t controlservice_get_var_u32(const void *ctx, controlservice_value_t *out)
{
    const uint32_t *var = ctx;

    out->u32 = *var;
    return 0;
}

uint8_t controlservice_set_var_u32(void *ctx, const controlservice_value_t *in)
{
    uint32_t *var = ctx;

    *var = in->u32;
    return 0;
}

uint8_t controlservice_get_var_i32(const void *ctx, controlservice_value_t *out)
{
    const int32_t *var = ctx;

    out->i32 = *var;
    return 0;
}

uint8_t controlservice_set_var_i32(void *ctx, const controlservice_value_t *in)
{
    int32_t *var = ctx;

    *var = in->i32;
    return 0;
}

/* Variable with a range: ctx points to a controlservice_range_t. */

/* Say which limit value is outside of, as the detail of the error. */
static uint8_t out_of_range(int64_t value, const controlservice_range_t *range)
{
    if (value < range->min) {
        controlservice_error_detail("%lld < min %lld", (long long)value,
                                    (long long)range->min);
    } else {
        controlservice_error_detail("%lld > max %lld", (long long)value,
                                    (long long)range->max);
    }
    return CONTROLSERVICE_ERROR_INVALID_VALUE;
}

uint8_t controlservice_get_range_bool(const void *ctx, controlservice_value_t *out)
{
    const controlservice_range_t *range = ctx;
    const bool *var = range->var;

    out->b = *var;
    return 0;
}

uint8_t controlservice_set_range_bool(void *ctx, const controlservice_value_t *in)
{
    const controlservice_range_t *range = ctx;
    bool *var = range->var;

    if (in->b < range->min || in->b > range->max) {
        return out_of_range(in->b, range);
    }
    *var = in->b;
    return 0;
}

uint8_t controlservice_get_range_u8(const void *ctx, controlservice_value_t *out)
{
    const controlservice_range_t *range = ctx;
    const uint8_t *var = range->var;

    out->u8 = *var;
    return 0;
}

uint8_t controlservice_set_range_u8(void *ctx, const controlservice_value_t *in)
{
    const controlservice_range_t *range = ctx;
    uint8_t *var = range->var;

    if (in->u8 < range->min || in->u8 > range->max) {
        return out_of_range(in->u8, range);
    }
    *var = in->u8;
    return 0;
}

uint8_t controlservice_get_range_i8(const void *ctx, controlservice_value_t *out)
{
    const controlservice_range_t *range = ctx;
    const int8_t *var = range->var;

    out->i8 = *var;
    return 0;
}

uint8_t controlservice_set_range_i8(void *ctx, const controlservice_value_t *in)
{
    const controlservice_range_t *range = ctx;
    int8_t *var = range->var;

    if (in->i8 < range->min || in->i8 > range->max) {
        return out_of_range(in->i8, range);
    }
    *var = in->i8;
    return 0;
}

uint8_t controlservice_get_range_u16(const void *ctx, controlservice_value_t *out)
{
    const controlservice_range_t *range = ctx;
    const uint16_t *var = range->var;

    out->u16 = *var;
    return 0;
}

uint8_t controlservice_set_range_u16(void *ctx, const controlservice_value_t *in)
{
    const controlservice_range_t *range = ctx;
    uint16_t *var = range->var;

    if (in->u16 < range->min || in->u16 > range->max) {
        return out_of_range(in->u16, range);
    }
    *var = in->u16;
    return 0;
}

uint8_t controlservice_get_range_i16(const void *ctx, controlservice_value_t *out)
{
    const controlservice_range_t *range = ctx;
    const int16_t *var = range->var;

    out->i16 = *var;
    return 0;
}

uint8_t controlservice_set_range_i16(void *ctx, const controlservice_value_t *in)
{
    const controlservice_range_t *range = ctx;
    int16_t *var = range->var;

    if (in->i16 < range->min || in->i16 > range->max) {
        return out_of_range(in->i16, range);
    }
    *var = in->i16;
    return 0;
}

uint8_t controlservice_get_range_u32(const void *ctx, controlservice_value_t *out)
{
    const controlservice_range_t *range = ctx;
    const uint32_t *var = range->var;

    out->u32 = *var;
    return 0;
}

uint8_t controlservice_set_range_u32(void *ctx, const controlservice_value_t *in)
{
    const controlservice_range_t *range = ctx;
    uint32_t *var = range->var;

    if (in->u32 < range->min || in->u32 > range->max) {
        return out_of_range(in->u32, range);
    }
    *var = in->u32;
    return 0;
}

uint8_t controlservice_get_range_i32(const void *ctx, controlservice_value_t *out)
{
    const controlservice_range_t *range = ctx;
    const int32_t *var = range->var;

    out->i32 = *var;
    return 0;
}

uint8_t controlservice_set_range_i32(void *ctx, const controlservice_value_t *in)
{
    const controlservice_range_t *range = ctx;
    int32_t *var = range->var;

    if (in->i32 < range->min || in->i32 > range->max) {
        return out_of_range(in->i32, range);
    }
    *var = in->i32;
    return 0;
}

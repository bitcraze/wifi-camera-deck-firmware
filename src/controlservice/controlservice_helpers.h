#pragma once

#include <stdint.h>

#include "controlservice_value.h"

/* Declarations of the helper functions that the registration macros of
 * controlservice.h refer to. Do not include this file directly: include
 * controlservice.h, which gets it through controlservice_detail.h. */

/* ctx of the get and set functions for a variable with a range. */
typedef struct {
    void *var;
    int64_t min;
    int64_t max;
} controlservice_range_t;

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

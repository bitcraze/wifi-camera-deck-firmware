#include "control_test_table.h"
#include "controlservice_meta.h"
#include "controlservice_notify.h"
#include "controlservice_registry.h"

#include <string.h>

uint8_t control_test_u8_rw;
uint8_t control_test_u8_r;
uint8_t control_test_u8_w;
bool control_test_bool_rw;
int32_t control_test_i32_rw;
uint8_t control_test_u8_range;
int16_t control_test_i16_range;
uint8_t dbg_var;
uint8_t control_test_u8_notify;

uint64_t control_test_u64;
uint8_t control_test_string_len;
uint8_t control_test_error_code;
uint8_t control_test_error_value;
unsigned int control_test_error_get_calls;
unsigned int control_test_error_set_calls;
const char *control_test_error_detail;

static uint8_t s_string[UINT8_MAX];

const controlservice_range_t control_test_u8_range_ctx = {
    .var = &control_test_u8_range, .min = 10, .max = 100,
};
const controlservice_range_t control_test_i16_range_ctx = {
    .var = &control_test_i16_range, .min = -500, .max = 500,
};

uint8_t control_test_get_u64(const void *ctx, controlservice_value_t *out)
{
    (void)ctx;
    out->u64 = control_test_u64;
    return 0;
}

uint8_t control_test_set_u64(void *ctx, const controlservice_value_t *in)
{
    (void)ctx;
    control_test_u64 = in->u64;
    return 0;
}

uint8_t control_test_get_string(const void *ctx, controlservice_value_t *out)
{
    (void)ctx;
    out->len = control_test_string_len;
    out->data = s_string;
    return 0;
}

uint8_t control_test_get_error(const void *ctx, controlservice_value_t *out)
{
    (void)ctx;
    control_test_error_get_calls++;
    if (control_test_error_detail != NULL) {
        controlservice_error_detail("%s", control_test_error_detail);
    }
    if (control_test_error_code != 0u) {
        return control_test_error_code;
    }
    out->u8 = control_test_error_value;
    return 0;
}

uint8_t control_test_set_error(void *ctx, const controlservice_value_t *in)
{
    (void)ctx;
    control_test_error_set_calls++;
    if (control_test_error_detail != NULL) {
        controlservice_error_detail("%s", control_test_error_detail);
    }
    if (control_test_error_code != 0u) {
        return control_test_error_code;
    }
    control_test_error_value = in->u8;
    return 0;
}

uint8_t control_test_get_notify(const void *ctx, controlservice_value_t *out)
{
    (void)ctx;
    out->u8 = control_test_u8_notify;
    return 0;
}

uint8_t control_test_set_notify(void *ctx, const controlservice_value_t *in)
{
    (void)ctx;
    control_test_u8_notify = in->u8;
    control_test_u8_r = in->u8;
    controlservice_notify("test.u8_r");
    return 0;
}

#define ENTRY(path_, type_, get, set, ctx_) \
    { .path = path_, .path_len = sizeof(path_) - 1, .type = type_, \
      .get_fn = get, .set_fn = set, .ctx = ctx_ }

/* Sorted by path, like the table that the linker builds. */
const controlservice_entry_t control_test_table[] = {
    ENTRY("debug.dbg_var", CONTROLSERVICE_VALUE_TYPE_U8,
          controlservice_get_var_u8, controlservice_set_var_u8, &dbg_var),
    ENTRY("meta.schema_modules", CONTROLSERVICE_VALUE_TYPE_BYTES,
          controlservice_get_meta_schema_modules, NULL, NULL),
    ENTRY("test.bool_rw", CONTROLSERVICE_VALUE_TYPE_BOOL,
          controlservice_get_var_bool, controlservice_set_var_bool,
          &control_test_bool_rw),
    ENTRY("test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
          control_test_get_error, control_test_set_error, NULL),
    ENTRY("test.i16_range", CONTROLSERVICE_VALUE_TYPE_I16,
          controlservice_get_range_i16, controlservice_set_range_i16,
          (void *)&control_test_i16_range_ctx),
    ENTRY("test.i32_rw", CONTROLSERVICE_VALUE_TYPE_I32,
          controlservice_get_var_i32, controlservice_set_var_i32,
          &control_test_i32_rw),
    ENTRY("test.string_fn", CONTROLSERVICE_VALUE_TYPE_STRING,
          control_test_get_string, NULL, NULL),
    ENTRY("test.u64_fn", CONTROLSERVICE_VALUE_TYPE_U64,
          control_test_get_u64, control_test_set_u64, NULL),
    ENTRY("test.u8_notify", CONTROLSERVICE_VALUE_TYPE_U8,
          control_test_get_notify, control_test_set_notify, NULL),
    ENTRY("test.u8_r", CONTROLSERVICE_VALUE_TYPE_U8,
          controlservice_get_var_u8, NULL, &control_test_u8_r),
    ENTRY("test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
          controlservice_get_range_u8, controlservice_set_range_u8,
          (void *)&control_test_u8_range_ctx),
    ENTRY("test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U8,
          controlservice_get_var_u8, controlservice_set_var_u8,
          &control_test_u8_rw),
    ENTRY("test.u8_w", CONTROLSERVICE_VALUE_TYPE_U8,
          NULL, controlservice_set_var_u8, &control_test_u8_w),
};

const size_t control_test_table_count =
    sizeof(control_test_table) / sizeof(control_test_table[0]);

void control_test_reset(void)
{
    control_test_u8_rw = 1u;
    control_test_u8_r = 7u;
    control_test_u8_w = 0u;
    control_test_bool_rw = false;
    control_test_i32_rw = 0;
    control_test_u8_range = 50u;
    control_test_i16_range = 0;
    dbg_var = 0u;
    control_test_u64 = 0u;
    control_test_string_len = 0u;
    control_test_error_code = 0u;
    control_test_error_value = 0u;
    control_test_error_get_calls = 0u;
    control_test_error_set_calls = 0u;
    control_test_error_detail = NULL;
    memset(s_string, 'a', sizeof(s_string));
}

void control_test_use_table(void)
{
    control_test_reset();
    controlservice_init_registry(control_test_table, control_test_table_count);
    controlservice_notify_reset();
}

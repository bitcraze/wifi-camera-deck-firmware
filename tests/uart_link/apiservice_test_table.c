#include "apiservice_test_table.h"
#include "apiservice_meta.h"
#include "apiservice_notify.h"
#include "apiservice_registry.h"

#include <string.h>

uint8_t apiservice_test_u8_rw;
uint8_t apiservice_test_u8_r;
uint8_t apiservice_test_u8_w;
bool apiservice_test_bool_rw;
int32_t apiservice_test_i32_rw;
uint8_t apiservice_test_u8_range;
int16_t apiservice_test_i16_range;
uint8_t dbg_var;
uint64_t apiservice_test_u64_rw;
int64_t apiservice_test_i64_range;
char apiservice_test_string_rw[8];
uint8_t apiservice_test_bytes_rw[4];
uint8_t apiservice_test_bytes_rw_len;
uint8_t apiservice_test_u8_notify;

uint64_t apiservice_test_u64;
uint8_t apiservice_test_string_len;
uint8_t apiservice_test_error_code;
uint8_t apiservice_test_error_value;
unsigned int apiservice_test_error_get_calls;
unsigned int apiservice_test_error_set_calls;
const char *apiservice_test_error_detail;
unsigned int apiservice_test_cmd_calls;
bool apiservice_test_cmd_arg_null;
bool apiservice_test_cmd_out_null;
uint8_t apiservice_test_cmd_out_type;
uint32_t apiservice_test_cmd_value;

static uint8_t s_string[UINT8_MAX];

const apiservice_range_t apiservice_test_u8_range_ctx = {
    .var = &apiservice_test_u8_range, .min = 10, .max = 100,
};
const apiservice_range_t apiservice_test_i16_range_ctx = {
    .var = &apiservice_test_i16_range, .min = -500, .max = 500,
};
const apiservice_range_t apiservice_test_i64_range_ctx = {
    .var = &apiservice_test_i64_range,
    .min = INT64_C(-5000000000), .max = INT64_C(5000000000),
};
const apiservice_buffer_t apiservice_test_string_rw_ctx = {
    .buf = apiservice_test_string_rw,
    .capacity = sizeof(apiservice_test_string_rw), .len = NULL,
};
const apiservice_buffer_t apiservice_test_bytes_rw_ctx = {
    .buf = apiservice_test_bytes_rw,
    .capacity = sizeof(apiservice_test_bytes_rw),
    .len = &apiservice_test_bytes_rw_len,
};

uint8_t apiservice_test_get_u64(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    out->u64 = apiservice_test_u64;
    return 0;
}

uint8_t apiservice_test_set_u64(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    apiservice_test_u64 = in->u64;
    return 0;
}

void apiservice_test_set_string(const uint8_t *data, uint8_t len)
{
    memcpy(s_string, data, len);
    apiservice_test_string_len = len;
}

uint8_t apiservice_test_get_string(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    out->len = apiservice_test_string_len;
    out->data = s_string;
    return 0;
}

uint8_t apiservice_test_get_error(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    apiservice_test_error_get_calls++;
    if (apiservice_test_error_detail != NULL) {
        apiservice_error_detail("%s", apiservice_test_error_detail);
    }
    if (apiservice_test_error_code != 0u) {
        return apiservice_test_error_code;
    }
    out->u8 = apiservice_test_error_value;
    return 0;
}

uint8_t apiservice_test_set_error(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    apiservice_test_error_set_calls++;
    if (apiservice_test_error_detail != NULL) {
        apiservice_error_detail("%s", apiservice_test_error_detail);
    }
    if (apiservice_test_error_code != 0u) {
        return apiservice_test_error_code;
    }
    apiservice_test_error_value = in->u8;
    return 0;
}

uint8_t apiservice_test_get_notify(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    out->u8 = apiservice_test_u8_notify;
    return 0;
}

uint8_t apiservice_test_set_notify(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    apiservice_test_u8_notify = in->u8;
    apiservice_test_u8_r = in->u8;
    apiservice_notify("test.u8_r");
    return 0;
}

/* What every test command function does first. Returns the error code that
 * the command function returns, 0 to go on. */
static uint8_t record_cmd(const apiservice_value_t *arg,
                          const apiservice_value_t *out)
{
    apiservice_test_cmd_calls++;
    apiservice_test_cmd_arg_null = arg == NULL;
    apiservice_test_cmd_out_null = out == NULL;
    apiservice_test_cmd_out_type = out == NULL ? 0u : out->type;
    if (apiservice_test_error_detail != NULL) {
        apiservice_error_detail("%s", apiservice_test_error_detail);
    }
    return apiservice_test_error_code;
}

uint8_t apiservice_test_cmd_none(const apiservice_value_t *arg,
                                 apiservice_value_t *out)
{
    return record_cmd(arg, out);
}

uint8_t apiservice_test_cmd_u16(const apiservice_value_t *arg,
                                apiservice_value_t *out)
{
    const uint8_t error_code = record_cmd(arg, out);

    if (error_code == 0u) {
        apiservice_test_cmd_value = arg->u16;
    }
    return error_code;
}

uint8_t apiservice_test_cmd_u32(const apiservice_value_t *arg,
                                apiservice_value_t *out)
{
    const uint8_t error_code = record_cmd(arg, out);

    if (error_code == 0u) {
        out->u32 = apiservice_test_cmd_value;
    }
    return error_code;
}

uint8_t apiservice_test_cmd_u16_u32(const apiservice_value_t *arg,
                                    apiservice_value_t *out)
{
    const uint8_t error_code = record_cmd(arg, out);

    if (error_code == 0u) {
        out->u32 = 2u * (uint32_t)arg->u16;
    }
    return error_code;
}

uint8_t apiservice_test_cmd_echo(const apiservice_value_t *arg,
                                 apiservice_value_t *out)
{
    const uint8_t error_code = record_cmd(arg, out);

    if (error_code == 0u) {
        out->len = arg->len;
        out->data = arg->data;
    }
    return error_code;
}

uint8_t apiservice_test_cmd_string(const apiservice_value_t *arg,
                                   apiservice_value_t *out)
{
    const uint8_t error_code = record_cmd(arg, out);

    if (error_code == 0u) {
        out->len = apiservice_test_string_len;
        out->data = s_string;
    }
    return error_code;
}

uint8_t apiservice_test_cmd_u8_r(const apiservice_value_t *arg,
                                 apiservice_value_t *out)
{
    const uint8_t error_code = record_cmd(arg, out);

    if (error_code == 0u) {
        apiservice_test_u8_r++;
        apiservice_notify("test.u8_r");
        out->u8 = apiservice_test_u8_r;
    }
    return error_code;
}

#define ENTRY(path_, type_, get, set, ctx_) \
    { .path = path_, .path_len = sizeof(path_) - 1, .type = type_, \
      .get_fn = get, .set_fn = set, .ctx = ctx_ }

/* Sorted by path, like the table that the linker builds. */
const apiservice_state_entry_t apiservice_test_table[] = {
    ENTRY("debug.dbg_var", APISERVICE_VALUE_TYPE_U8,
          apiservice_get_var_u8, apiservice_set_var_u8, &dbg_var),
    ENTRY("meta.schema_module_count", APISERVICE_VALUE_TYPE_U8,
          apiservice_get_meta_schema_module_count, NULL, NULL),
    ENTRY("test.bool_rw", APISERVICE_VALUE_TYPE_BOOL,
          apiservice_get_var_bool, apiservice_set_var_bool,
          &apiservice_test_bool_rw),
    ENTRY("test.bytes_rw", APISERVICE_VALUE_TYPE_BYTES,
          apiservice_get_bytes, apiservice_set_bytes,
          (void *)&apiservice_test_bytes_rw_ctx),
    ENTRY("test.error_fn", APISERVICE_VALUE_TYPE_U8,
          apiservice_test_get_error, apiservice_test_set_error, NULL),
    ENTRY("test.i16_range", APISERVICE_VALUE_TYPE_I16,
          apiservice_get_range_i16, apiservice_set_range_i16,
          (void *)&apiservice_test_i16_range_ctx),
    ENTRY("test.i32_rw", APISERVICE_VALUE_TYPE_I32,
          apiservice_get_var_i32, apiservice_set_var_i32,
          &apiservice_test_i32_rw),
    ENTRY("test.i64_range", APISERVICE_VALUE_TYPE_I64,
          apiservice_get_range_i64, apiservice_set_range_i64,
          (void *)&apiservice_test_i64_range_ctx),
    ENTRY("test.string_fn", APISERVICE_VALUE_TYPE_STRING,
          apiservice_test_get_string, NULL, NULL),
    ENTRY("test.string_rw", APISERVICE_VALUE_TYPE_STRING,
          apiservice_get_string, apiservice_set_string,
          (void *)&apiservice_test_string_rw_ctx),
    ENTRY("test.u64_fn", APISERVICE_VALUE_TYPE_U64,
          apiservice_test_get_u64, apiservice_test_set_u64, NULL),
    ENTRY("test.u64_rw", APISERVICE_VALUE_TYPE_U64,
          apiservice_get_var_u64, apiservice_set_var_u64,
          &apiservice_test_u64_rw),
    ENTRY("test.u8_notify", APISERVICE_VALUE_TYPE_U8,
          apiservice_test_get_notify, apiservice_test_set_notify, NULL),
    ENTRY("test.u8_r", APISERVICE_VALUE_TYPE_U8,
          apiservice_get_var_u8, NULL, &apiservice_test_u8_r),
    ENTRY("test.u8_range", APISERVICE_VALUE_TYPE_U8,
          apiservice_get_range_u8, apiservice_set_range_u8,
          (void *)&apiservice_test_u8_range_ctx),
    ENTRY("test.u8_rw", APISERVICE_VALUE_TYPE_U8,
          apiservice_get_var_u8, apiservice_set_var_u8,
          &apiservice_test_u8_rw),
    ENTRY("test.u8_w", APISERVICE_VALUE_TYPE_U8,
          NULL, apiservice_set_var_u8, &apiservice_test_u8_w),
};

const size_t apiservice_test_table_count =
    sizeof(apiservice_test_table) / sizeof(apiservice_test_table[0]);

#define CMD_ENTRY(path_, arg_type_, result_type_, fn_) \
    { .path = path_, .path_len = sizeof(path_) - 1, .arg_type = arg_type_, \
      .result_type = result_type_, .cmd_fn = fn_ }

/* Sorted by path, like the table that the linker builds. test.u8_r is also
 * in the state entry table. */
const apiservice_cmd_entry_t apiservice_test_cmd_table[] = {
    CMD_ENTRY("meta.schema_module", APISERVICE_VALUE_TYPE_U8,
              APISERVICE_VALUE_TYPE_BYTES, apiservice_cmd_meta_schema_module),
    CMD_ENTRY("test.cmd_echo", APISERVICE_VALUE_TYPE_BYTES,
              APISERVICE_VALUE_TYPE_BYTES, apiservice_test_cmd_echo),
    CMD_ENTRY("test.cmd_none", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE,
              apiservice_test_cmd_none),
    CMD_ENTRY("test.cmd_string", APISERVICE_CMD_NONE,
              APISERVICE_VALUE_TYPE_STRING, apiservice_test_cmd_string),
    CMD_ENTRY("test.cmd_u16", APISERVICE_VALUE_TYPE_U16, APISERVICE_CMD_NONE,
              apiservice_test_cmd_u16),
    CMD_ENTRY("test.cmd_u16_u32", APISERVICE_VALUE_TYPE_U16,
              APISERVICE_VALUE_TYPE_U32, apiservice_test_cmd_u16_u32),
    CMD_ENTRY("test.cmd_u32", APISERVICE_CMD_NONE, APISERVICE_VALUE_TYPE_U32,
              apiservice_test_cmd_u32),
    CMD_ENTRY("test.u8_r", APISERVICE_CMD_NONE, APISERVICE_VALUE_TYPE_U8,
              apiservice_test_cmd_u8_r),
};

const size_t apiservice_test_cmd_table_count =
    sizeof(apiservice_test_cmd_table) / sizeof(apiservice_test_cmd_table[0]);

#define CONTRACT_ENTRY(ns_, id_, major_, minor_, flags_) \
    { .ns = ns_, .ns_len = sizeof(ns_) - 1, .id = id_, \
      .id_len = sizeof(id_) - 1, .major = major_, .minor = minor_, \
      .flags = flags_ }

/* Sorted by namespace, like the table that the linker builds. */
const apiservice_contract_entry_t apiservice_test_contract_table[] = {
    CONTRACT_ENTRY("debug", "test.debug", 2, 0, 0),
    CONTRACT_ENTRY("test", "bitcraze.test", 0, 1, APISERVICE_TRUSTED_WRITE),
};

const size_t apiservice_test_contract_table_count =
    sizeof(apiservice_test_contract_table) /
    sizeof(apiservice_test_contract_table[0]);

void apiservice_test_reset(void)
{
    apiservice_test_u8_rw = 1u;
    apiservice_test_u8_r = 7u;
    apiservice_test_u8_w = 0u;
    apiservice_test_bool_rw = false;
    apiservice_test_i32_rw = 0;
    apiservice_test_u8_range = 50u;
    apiservice_test_i16_range = 0;
    dbg_var = 0u;
    apiservice_test_u64_rw = 0u;
    apiservice_test_i64_range = 0;
    memset(apiservice_test_string_rw, 0, sizeof(apiservice_test_string_rw));
    memset(apiservice_test_bytes_rw, 0, sizeof(apiservice_test_bytes_rw));
    apiservice_test_bytes_rw_len = 0u;
    apiservice_test_u64 = 0u;
    apiservice_test_string_len = 0u;
    apiservice_test_error_code = 0u;
    apiservice_test_error_value = 0u;
    apiservice_test_error_get_calls = 0u;
    apiservice_test_error_set_calls = 0u;
    apiservice_test_error_detail = NULL;
    apiservice_test_cmd_calls = 0u;
    apiservice_test_cmd_arg_null = false;
    apiservice_test_cmd_out_null = false;
    apiservice_test_cmd_out_type = 0u;
    apiservice_test_cmd_value = 0u;
    memset(s_string, 'a', sizeof(s_string));
}

void apiservice_test_use_table(void)
{
    apiservice_test_reset();
    apiservice_init_registry(apiservice_test_table, apiservice_test_table_count,
                             apiservice_test_cmd_table,
                             apiservice_test_cmd_table_count,
                             apiservice_test_contract_table,
                             apiservice_test_contract_table_count);
    apiservice_notify_reset();
}

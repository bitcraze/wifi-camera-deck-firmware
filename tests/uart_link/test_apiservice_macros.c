#include "test_support.h"
#include "apiservice_test_table.h"
#include "apiservice.h"
#include "apiservice_meta.h"
#include "apiservice_registry.h"

/* Compare char and uint8_t data with the uint8_t helper. */
#define ASSERT_MEM_EQ(expected, actual, length)                                \
    TEST_ASSERT_BYTES_EQ((const uint8_t *)(expected),                          \
                         (const uint8_t *)(actual), (length))

/* The test paths, registered with the registration macros. This test is
 * linked with apiservice_table.ld, so the linker builds the entry tables from
 * these lines and from the one in apiservice_meta.c. The order here is not
 * the order of the tables. */
APISERVICE_VAR("test.u8_w", apiservice_test_u8_w, W);
APISERVICE_VAR("test.u8_rw", apiservice_test_u8_rw, RW);
APISERVICE_VAR("test.u8_r", apiservice_test_u8_r, R);
APISERVICE_STATE_FN("test.u64_fn", APISERVICE_VALUE_TYPE_U64,
                    apiservice_test_get_u64, apiservice_test_set_u64);
APISERVICE_RANGE("test.u8_range", apiservice_test_u8_range, 10, 100);
APISERVICE_VAR("test.bool_rw", apiservice_test_bool_rw, RW);
APISERVICE_STATE_FN("test.string_fn", APISERVICE_VALUE_TYPE_STRING,
                    apiservice_test_get_string, NULL);
APISERVICE_VAR("test.i32_rw", apiservice_test_i32_rw, RW);
APISERVICE_RANGE("test.i16_range", apiservice_test_i16_range, -500, 500);
APISERVICE_DEBUG(dbg_var);
APISERVICE_STATE_FN("test.error_fn", APISERVICE_VALUE_TYPE_U8,
                    apiservice_test_get_error, apiservice_test_set_error);
APISERVICE_STATE_FN("test.u8_notify", APISERVICE_VALUE_TYPE_U8,
                    apiservice_test_get_notify, apiservice_test_set_notify);
APISERVICE_VAR("test.u64_rw", apiservice_test_u64_rw, RW);
APISERVICE_RANGE("test.i64_range", apiservice_test_i64_range,
                 INT64_C(-5000000000), INT64_C(5000000000));
APISERVICE_STRING("test.string_rw", apiservice_test_string_rw, RW);
APISERVICE_BYTES("test.bytes_rw", apiservice_test_bytes_rw,
                 apiservice_test_bytes_rw_len, RW);

/* The commands of the hand-written command entry table. test.u8_r is also a
 * state, registered above. */
APISERVICE_CMD("test.u8_r", APISERVICE_CMD_NONE, APISERVICE_VALUE_TYPE_U8,
               apiservice_test_cmd_u8_r);
APISERVICE_CMD("test.cmd_u32", APISERVICE_CMD_NONE, APISERVICE_VALUE_TYPE_U32,
               apiservice_test_cmd_u32);
APISERVICE_CMD("test.cmd_u16_u32", APISERVICE_VALUE_TYPE_U16,
               APISERVICE_VALUE_TYPE_U32, apiservice_test_cmd_u16_u32);
APISERVICE_CMD("test.cmd_none", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE,
               apiservice_test_cmd_none);
APISERVICE_CMD("test.cmd_u16", APISERVICE_VALUE_TYPE_U16, APISERVICE_CMD_NONE,
               apiservice_test_cmd_u16);
APISERVICE_CMD("test.cmd_string", APISERVICE_CMD_NONE,
               APISERVICE_VALUE_TYPE_STRING, apiservice_test_cmd_string);
APISERVICE_CMD("test.cmd_echo", APISERVICE_VALUE_TYPE_BYTES,
               APISERVICE_VALUE_TYPE_BYTES, apiservice_test_cmd_echo);

/* The contracts of the hand-written contract entry table, in another order. */
APISERVICE_CONTRACT("test", "bitcraze.test", 0, 1, APISERVICE_TRUSTED_WRITE);
APISERVICE_CONTRACT("debug", "test.debug", 2, 0, 0);

/* Access of string and bytes, checked on the entry only. These are not in
 * the hand-written table. */
static char s_string_r[4];
static char s_string_w[4];
static uint8_t s_bytes_r[2];
static uint8_t s_bytes_r_len;
static uint8_t s_bytes_w[2];
static uint8_t s_bytes_w_len;
APISERVICE_STRING("zz.string_r", s_string_r, R);
APISERVICE_STRING("zz.string_w", s_string_w, W);
APISERVICE_BYTES("zz.bytes_r", s_bytes_r, s_bytes_r_len, R);
APISERVICE_BYTES("zz.bytes_w", s_bytes_w, s_bytes_w_len, W);

/* A static variable of every supported C type, to check the type lookup. */
static bool s_bool;
static uint8_t s_u8;
static int8_t s_i8;
static uint16_t s_u16;
static int16_t s_i16;
static uint32_t s_u32;
static int32_t s_i32;
static uint64_t s_u64;
static int64_t s_i64;

extern const apiservice_state_entry_t g_apiservice_state_start[];
extern const apiservice_state_entry_t g_apiservice_state_end[];
extern const apiservice_cmd_entry_t g_apiservice_cmd_start[];
extern const apiservice_cmd_entry_t g_apiservice_cmd_end[];
extern const apiservice_contract_entry_t g_apiservice_contract_start[];
extern const apiservice_contract_entry_t g_apiservice_contract_end[];

static size_t table_count(void)
{
    return (size_t)(g_apiservice_state_end - g_apiservice_state_start);
}

static size_t cmd_table_count(void)
{
    return (size_t)(g_apiservice_cmd_end - g_apiservice_cmd_start);
}

static const apiservice_state_entry_t *find(const char *path)
{
    const apiservice_state_entry_t *entry =
        apiservice_find_state_entry((const uint8_t *)path,
                                    (uint8_t)strlen(path));
    TEST_ASSERT_TRUE(entry != NULL);
    return entry;
}

static void test_table_has_one_entry_per_registration_with_no_gaps(void)
{
    const size_t bytes = (size_t)((const char *)g_apiservice_state_end -
                                  (const char *)g_apiservice_state_start);

    /* 16 registrations of the hand-written table,
     * meta.schema_module_count and the 4 zz. registrations, which sort
     * last. */
    TEST_ASSERT_EQ_INT(21u, table_count());
    TEST_ASSERT_EQ_INT(21u * sizeof(apiservice_state_entry_t), bytes);
    TEST_ASSERT_EQ_INT(apiservice_test_table_count + 4u, table_count());

    /* A gap would show as an entry with no path or a wrong path_len. */
    for (size_t i = 0u; i < table_count(); i++) {
        const apiservice_state_entry_t *entry = &g_apiservice_state_start[i];

        TEST_ASSERT_TRUE(entry->path != NULL);
        TEST_ASSERT_EQ_INT(strlen(entry->path), entry->path_len);
        TEST_ASSERT_TRUE(entry->get_fn != NULL || entry->set_fn != NULL);
    }
}

static void test_table_is_sorted_by_path(void)
{
    for (size_t i = 1u; i < table_count(); i++) {
        TEST_ASSERT_TRUE(strcmp(g_apiservice_state_start[i - 1u].path,
                                g_apiservice_state_start[i].path) < 0);
    }
}

/* The hand-written table of the other tests is the reference: the macros must
 * give the same path, type and functions for every entry. */
static void test_table_matches_the_hand_written_table(void)
{
    for (size_t i = 0u; i < apiservice_test_table_count; i++) {
        const apiservice_state_entry_t *entry = &g_apiservice_state_start[i];
        const apiservice_state_entry_t *expected = &apiservice_test_table[i];

        TEST_ASSERT_EQ_INT(0, strcmp(expected->path, entry->path));
        TEST_ASSERT_EQ_INT(expected->path_len, entry->path_len);
        TEST_ASSERT_EQ_INT(expected->type, entry->type);
        TEST_ASSERT_TRUE(expected->get_fn == entry->get_fn);
        TEST_ASSERT_TRUE(expected->set_fn == entry->set_fn);
    }
}

static void test_cmd_table_has_one_entry_per_registration_with_no_gaps(void)
{
    const size_t bytes = (size_t)((const char *)g_apiservice_cmd_end -
                                  (const char *)g_apiservice_cmd_start);

    /* 7 registrations here and meta.schema_module. */
    TEST_ASSERT_EQ_INT(8u, cmd_table_count());
    TEST_ASSERT_EQ_INT(8u * sizeof(apiservice_cmd_entry_t), bytes);
    TEST_ASSERT_EQ_INT(apiservice_test_cmd_table_count, cmd_table_count());

    /* A gap would show as an entry with no path or a wrong path_len. */
    for (size_t i = 0u; i < cmd_table_count(); i++) {
        const apiservice_cmd_entry_t *entry = &g_apiservice_cmd_start[i];

        TEST_ASSERT_TRUE(entry->path != NULL);
        TEST_ASSERT_EQ_INT(strlen(entry->path), entry->path_len);
        TEST_ASSERT_TRUE(entry->cmd_fn != NULL);
    }
}

static void test_cmd_table_is_sorted_by_path(void)
{
    for (size_t i = 1u; i < cmd_table_count(); i++) {
        TEST_ASSERT_TRUE(strcmp(g_apiservice_cmd_start[i - 1u].path,
                                g_apiservice_cmd_start[i].path) < 0);
    }
}

/* The macros must give the same path, types and function as the
 * hand-written command entry table. */
static void test_cmd_table_matches_the_hand_written_table(void)
{
    for (size_t i = 0u; i < apiservice_test_cmd_table_count; i++) {
        const apiservice_cmd_entry_t *entry = &g_apiservice_cmd_start[i];
        const apiservice_cmd_entry_t *expected = &apiservice_test_cmd_table[i];

        TEST_ASSERT_EQ_INT(0, strcmp(expected->path, entry->path));
        TEST_ASSERT_EQ_INT(expected->path_len, entry->path_len);
        TEST_ASSERT_EQ_INT(expected->arg_type, entry->arg_type);
        TEST_ASSERT_EQ_INT(expected->result_type, entry->result_type);
        TEST_ASSERT_TRUE(expected->cmd_fn == entry->cmd_fn);
    }
}

/* The contract entry table: one entry per APISERVICE_CONTRACT, sorted by
 * namespace, the same as the hand-written table. */
static void test_contract_table_matches_the_hand_written_table(void)
{
    const size_t count =
        (size_t)(g_apiservice_contract_end - g_apiservice_contract_start);
    const size_t bytes = (size_t)((const char *)g_apiservice_contract_end -
                                  (const char *)g_apiservice_contract_start);

    TEST_ASSERT_EQ_INT(2u, count);
    TEST_ASSERT_EQ_INT(2u * sizeof(apiservice_contract_entry_t), bytes);
    TEST_ASSERT_EQ_INT(apiservice_test_contract_table_count, count);
    TEST_ASSERT_EQ_INT(count, apiservice_contract_entry_count());
    for (size_t i = 0u; i < count; i++) {
        const apiservice_contract_entry_t *entry = &g_apiservice_contract_start[i];
        const apiservice_contract_entry_t *expected =
            &apiservice_test_contract_table[i];

        TEST_ASSERT_TRUE(apiservice_contract_entry_at(i) == entry);
        TEST_ASSERT_EQ_INT(0, strcmp(expected->ns, entry->ns));
        TEST_ASSERT_EQ_INT(expected->ns_len, entry->ns_len);
        TEST_ASSERT_EQ_INT(0, strcmp(expected->id, entry->id));
        TEST_ASSERT_EQ_INT(expected->id_len, entry->id_len);
        TEST_ASSERT_EQ_INT(expected->major, entry->major);
        TEST_ASSERT_EQ_INT(expected->minor, entry->minor);
        TEST_ASSERT_EQ_INT(expected->flags, entry->flags);
    }
    TEST_ASSERT_TRUE(apiservice_contract_entry_at(count) == NULL);
}

/* test.u8_r is registered both ways and is found in both tables. */
static void test_path_in_both_tables(void)
{
    const apiservice_cmd_entry_t *cmd =
        apiservice_find_cmd_entry((const uint8_t *)"test.u8_r", 9u);

    TEST_ASSERT_TRUE(find("test.u8_r")->get_fn == apiservice_get_var_u8);
    TEST_ASSERT_TRUE(cmd != NULL);
    TEST_ASSERT_TRUE(cmd->cmd_fn == apiservice_test_cmd_u8_r);
    /* A state only is not a command, and a command only is not a state. */
    TEST_ASSERT_TRUE(apiservice_find_cmd_entry(
                         (const uint8_t *)"test.u8_rw", 10u) == NULL);
    TEST_ASSERT_TRUE(apiservice_find_state_entry(
                         (const uint8_t *)"test.cmd_none", 13u) == NULL);
}

static void test_type_is_taken_from_the_c_type(void)
{
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_BOOL, APISERVICE_TYPE_OF(s_bool));
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U8, APISERVICE_TYPE_OF(s_u8));
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_I8, APISERVICE_TYPE_OF(s_i8));
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U16, APISERVICE_TYPE_OF(s_u16));
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_I16, APISERVICE_TYPE_OF(s_i16));
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U32, APISERVICE_TYPE_OF(s_u32));
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_I32, APISERVICE_TYPE_OF(s_i32));
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U64, APISERVICE_TYPE_OF(s_u64));
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_I64, APISERVICE_TYPE_OF(s_i64));

    TEST_ASSERT_TRUE(APISERVICE_VAR_GET_FN_OF(s_bool) == apiservice_get_var_bool);
    TEST_ASSERT_TRUE(APISERVICE_VAR_SET_FN_OF(s_i8) == apiservice_set_var_i8);
    TEST_ASSERT_TRUE(APISERVICE_VAR_GET_FN_OF(s_u16) == apiservice_get_var_u16);
    TEST_ASSERT_TRUE(APISERVICE_VAR_SET_FN_OF(s_u32) == apiservice_set_var_u32);
    TEST_ASSERT_TRUE(APISERVICE_RANGE_GET_FN_OF(s_i16) == apiservice_get_range_i16);
    TEST_ASSERT_TRUE(APISERVICE_RANGE_SET_FN_OF(s_i32) == apiservice_set_range_i32);
    TEST_ASSERT_TRUE(APISERVICE_RANGE_SET_FN_OF(s_u8) == apiservice_set_range_u8);
    TEST_ASSERT_TRUE(APISERVICE_VAR_GET_FN_OF(s_u64) == apiservice_get_var_u64);
    TEST_ASSERT_TRUE(APISERVICE_VAR_SET_FN_OF(s_u64) == apiservice_set_var_u64);
    TEST_ASSERT_TRUE(APISERVICE_VAR_GET_FN_OF(s_i64) == apiservice_get_var_i64);
    TEST_ASSERT_TRUE(APISERVICE_VAR_SET_FN_OF(s_i64) == apiservice_set_var_i64);
    TEST_ASSERT_TRUE(APISERVICE_RANGE_GET_FN_OF(s_i64) == apiservice_get_range_i64);
    TEST_ASSERT_TRUE(APISERVICE_RANGE_SET_FN_OF(s_i64) == apiservice_set_range_i64);

    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_BOOL, find("test.bool_rw")->type);
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_I32, find("test.i32_rw")->type);
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_I16, find("test.i16_range")->type);
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U8, find("test.u8_range")->type);
}

static void test_apiservice_var_access(void)
{
    const apiservice_state_entry_t *r = find("test.u8_r");
    const apiservice_state_entry_t *w = find("test.u8_w");
    const apiservice_state_entry_t *rw = find("test.u8_rw");

    TEST_ASSERT_TRUE(r->get_fn == apiservice_get_var_u8);
    TEST_ASSERT_TRUE(r->set_fn == NULL);
    TEST_ASSERT_TRUE(r->ctx == &apiservice_test_u8_r);

    TEST_ASSERT_TRUE(w->get_fn == NULL);
    TEST_ASSERT_TRUE(w->set_fn == apiservice_set_var_u8);
    TEST_ASSERT_TRUE(w->ctx == &apiservice_test_u8_w);

    TEST_ASSERT_TRUE(rw->get_fn == apiservice_get_var_u8);
    TEST_ASSERT_TRUE(rw->set_fn == apiservice_set_var_u8);
    TEST_ASSERT_TRUE(rw->ctx == &apiservice_test_u8_rw);
}

static void test_apiservice_range(void)
{
    const apiservice_state_entry_t *entry = find("test.i16_range");
    const apiservice_range_t *range = entry->ctx;
    apiservice_value_t value = {0};

    TEST_ASSERT_TRUE(range->var == &apiservice_test_i16_range);
    TEST_ASSERT_TRUE(range->min == -500);
    TEST_ASSERT_TRUE(range->max == 500);

    apiservice_test_i16_range = 3;
    value.i16 = 501;
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,
                       entry->set_fn(entry->ctx, &value));
    value.i16 = -501;
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,
                       entry->set_fn(entry->ctx, &value));
    TEST_ASSERT_EQ_INT(3, apiservice_test_i16_range);
    value.i16 = -500;
    TEST_ASSERT_EQ_INT(0, entry->set_fn(entry->ctx, &value));
    TEST_ASSERT_EQ_INT(-500, apiservice_test_i16_range);

    entry = find("test.u8_range");
    range = entry->ctx;
    TEST_ASSERT_TRUE(range->var == &apiservice_test_u8_range);
    TEST_ASSERT_TRUE(range->min == 10);
    TEST_ASSERT_TRUE(range->max == 100);
    TEST_ASSERT_TRUE(entry->get_fn != NULL && entry->set_fn != NULL);
}

static void test_apiservice_64_bit(void)
{
    const apiservice_state_entry_t *entry = find("test.u64_rw");
    const apiservice_range_t *range;

    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U64, entry->type);
    TEST_ASSERT_TRUE(entry->ctx == &apiservice_test_u64_rw);

    entry = find("test.i64_range");
    range = entry->ctx;
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_I64, entry->type);
    TEST_ASSERT_TRUE(range->var == &apiservice_test_i64_range);
    TEST_ASSERT_TRUE(range->min == INT64_C(-5000000000));
    TEST_ASSERT_TRUE(range->max == INT64_C(5000000000));
}

static void test_apiservice_string_and_bytes(void)
{
    const apiservice_state_entry_t *entry = find("test.string_rw");
    const apiservice_buffer_t *buffer = entry->ctx;

    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_STRING, entry->type);
    TEST_ASSERT_TRUE(entry->get_fn == apiservice_get_string);
    TEST_ASSERT_TRUE(entry->set_fn == apiservice_set_string);
    TEST_ASSERT_TRUE(buffer->buf == apiservice_test_string_rw);
    TEST_ASSERT_EQ_INT(8, buffer->capacity);
    TEST_ASSERT_TRUE(buffer->len == NULL);

    entry = find("test.bytes_rw");
    buffer = entry->ctx;
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_BYTES, entry->type);
    TEST_ASSERT_TRUE(entry->get_fn == apiservice_get_bytes);
    TEST_ASSERT_TRUE(entry->set_fn == apiservice_set_bytes);
    TEST_ASSERT_TRUE(buffer->buf == apiservice_test_bytes_rw);
    TEST_ASSERT_EQ_INT(4, buffer->capacity);
    TEST_ASSERT_TRUE(buffer->len == &apiservice_test_bytes_rw_len);

    entry = find("zz.string_r");
    TEST_ASSERT_TRUE(entry->get_fn == apiservice_get_string);
    TEST_ASSERT_TRUE(entry->set_fn == NULL);
    entry = find("zz.string_w");
    TEST_ASSERT_TRUE(entry->get_fn == NULL);
    TEST_ASSERT_TRUE(entry->set_fn == apiservice_set_string);
    entry = find("zz.bytes_r");
    TEST_ASSERT_TRUE(entry->get_fn == apiservice_get_bytes);
    TEST_ASSERT_TRUE(entry->set_fn == NULL);
    TEST_ASSERT_TRUE(((const apiservice_buffer_t *)entry->ctx)->len == &s_bytes_r_len);
    entry = find("zz.bytes_w");
    TEST_ASSERT_TRUE(entry->get_fn == NULL);
    TEST_ASSERT_TRUE(entry->set_fn == apiservice_set_bytes);
    TEST_ASSERT_TRUE(((const apiservice_buffer_t *)entry->ctx)->buf == s_bytes_w);
    (void)s_string_r;
    (void)s_string_w;
    (void)s_bytes_w_len;
}

static void test_apiservice_debug(void)
{
    const apiservice_state_entry_t *entry = find("debug.dbg_var");

    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U8, entry->type);
    TEST_ASSERT_TRUE(entry->get_fn == apiservice_get_var_u8);
    TEST_ASSERT_TRUE(entry->set_fn == apiservice_set_var_u8);
    TEST_ASSERT_TRUE(entry->ctx == &dbg_var);
}

static void test_apiservice_state_fn(void)
{
    const apiservice_state_entry_t *entry = find("test.u64_fn");

    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U64, entry->type);
    TEST_ASSERT_TRUE(entry->get_fn == apiservice_test_get_u64);
    TEST_ASSERT_TRUE(entry->set_fn == apiservice_test_set_u64);
    TEST_ASSERT_TRUE(entry->ctx == NULL);

    entry = find("test.string_fn");
    TEST_ASSERT_TRUE(entry->get_fn == apiservice_test_get_string);
    TEST_ASSERT_TRUE(entry->set_fn == NULL);
    TEST_ASSERT_TRUE(entry->ctx == NULL);

    entry = find("meta.schema_module_count");
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U8, entry->type);
    TEST_ASSERT_TRUE(entry->get_fn == apiservice_get_meta_schema_module_count);
    TEST_ASSERT_TRUE(entry->set_fn == NULL);
    TEST_ASSERT_TRUE(entry->ctx == NULL);
}

static void assert_response(const uint8_t *request, uint16_t request_len,
                            const uint8_t *expected, uint16_t expected_len)
{
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];
    size_t response_len = 0u;

    TEST_ASSERT_TRUE(apiservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(expected_len, response_len);
    TEST_ASSERT_BYTES_EQ(expected, response, response_len);
}

/* SET then GET of the new types through the handler, as a client sees them. */
static void test_new_types_through_the_handler(void)
{
    const uint8_t set_u64[] = {
        APISERVICE_OP_SET, 0x10, 0x0b,
        't', 'e', 's', 't', '.', 'u', '6', '4', '_', 'r', 'w',
        APISERVICE_VALUE_TYPE_U64, 0x08,
        0xef, 0xcd, 0xab, 0x89, 0x67, 0x45, 0x23, 0xf1,
    };
    const uint8_t get_u64[] = {
        APISERVICE_OP_GET, 0x11, 0x0b,
        't', 'e', 's', 't', '.', 'u', '6', '4', '_', 'r', 'w',
    };
    /* -5000000001 is just below the range. */
    const uint8_t set_i64_out_of_range[] = {
        APISERVICE_OP_SET, 0x12, 0x0e,
        't', 'e', 's', 't', '.', 'i', '6', '4', '_', 'r', 'a', 'n', 'g', 'e',
        APISERVICE_VALUE_TYPE_I64, 0x08,
        0xff, 0x0d, 0xfa, 0xd5, 0xfe, 0xff, 0xff, 0xff,
    };
    /* -5000000000, the lower limit. */
    const uint8_t set_i64[] = {
        APISERVICE_OP_SET, 0x13, 0x0e,
        't', 'e', 's', 't', '.', 'i', '6', '4', '_', 'r', 'a', 'n', 'g', 'e',
        APISERVICE_VALUE_TYPE_I64, 0x08,
        0x00, 0x0e, 0xfa, 0xd5, 0xfe, 0xff, 0xff, 0xff,
    };
    const uint8_t set_string[] = {
        APISERVICE_OP_SET, 0x14, 0x0e,
        't', 'e', 's', 't', '.', 's', 't', 'r', 'i', 'n', 'g', '_', 'r', 'w',
        APISERVICE_VALUE_TYPE_STRING, 0x03, 'a', 'b', 'c',
    };
    const uint8_t set_string_too_long[] = {
        APISERVICE_OP_SET, 0x15, 0x0e,
        't', 'e', 's', 't', '.', 's', 't', 'r', 'i', 'n', 'g', '_', 'r', 'w',
        APISERVICE_VALUE_TYPE_STRING, 0x08,
        '1', '2', '3', '4', '5', '6', '7', '8',
    };
    const uint8_t get_string[] = {
        APISERVICE_OP_GET, 0x16, 0x0e,
        't', 'e', 's', 't', '.', 's', 't', 'r', 'i', 'n', 'g', '_', 'r', 'w',
    };
    const uint8_t set_bytes[] = {
        APISERVICE_OP_SET, 0x17, 0x0d,
        't', 'e', 's', 't', '.', 'b', 'y', 't', 'e', 's', '_', 'r', 'w',
        APISERVICE_VALUE_TYPE_BYTES, 0x02, 0x00, 0xff,
    };
    const uint8_t get_bytes[] = {
        APISERVICE_OP_GET, 0x18, 0x0d,
        't', 'e', 's', 't', '.', 'b', 'y', 't', 'e', 's', '_', 'r', 'w',
    };

    assert_response(set_u64, sizeof(set_u64),
                    (const uint8_t[]){ APISERVICE_OP_OK, 0x10 }, 2u);
    TEST_ASSERT_TRUE(apiservice_test_u64_rw == UINT64_C(0xf123456789abcdef));
    assert_response(get_u64, sizeof(get_u64),
                    (const uint8_t[]){ APISERVICE_OP_VALUE, 0x11,
                                       APISERVICE_VALUE_TYPE_U64, 0x08,
                                       0xef, 0xcd, 0xab, 0x89,
                                       0x67, 0x45, 0x23, 0xf1 },
                    12u);

    apiservice_test_i64_range = 7;
    assert_response(set_i64_out_of_range, sizeof(set_i64_out_of_range),
                    (const uint8_t[]){ APISERVICE_OP_ERROR, 0x12,
                                       APISERVICE_ERROR_INVALID_VALUE, 21,
                                       'b', 'e', 'l', 'o', 'w', ' ',
                                       'm', 'i', 'n', ' ',
                                       '-', '5', '0', '0', '0', '0', '0', '0',
                                       '0', '0', '0' },
                    25u);
    TEST_ASSERT_TRUE(apiservice_test_i64_range == 7);
    assert_response(set_i64, sizeof(set_i64),
                    (const uint8_t[]){ APISERVICE_OP_OK, 0x13 }, 2u);
    TEST_ASSERT_TRUE(apiservice_test_i64_range == INT64_C(-5000000000));

    assert_response(set_string, sizeof(set_string),
                    (const uint8_t[]){ APISERVICE_OP_OK, 0x14 }, 2u);
    ASSERT_MEM_EQ("abc", apiservice_test_string_rw, 4);
    assert_response(set_string_too_long, sizeof(set_string_too_long),
                    (const uint8_t[]){ APISERVICE_OP_ERROR, 0x15,
                                       APISERVICE_ERROR_INVALID_VALUE, 16,
                                       'l', 'e', 'n', 'g', 't', 'h', ' ',
                                       '8', ' ', '>', ' ',
                                       'm', 'a', 'x', ' ', '7' },
                    20u);
    assert_response(get_string, sizeof(get_string),
                    (const uint8_t[]){ APISERVICE_OP_VALUE, 0x16,
                                       APISERVICE_VALUE_TYPE_STRING, 0x03,
                                       'a', 'b', 'c' },
                    7u);

    assert_response(set_bytes, sizeof(set_bytes),
                    (const uint8_t[]){ APISERVICE_OP_OK, 0x17 }, 2u);
    TEST_ASSERT_EQ_INT(2, apiservice_test_bytes_rw_len);
    assert_response(get_bytes, sizeof(get_bytes),
                    (const uint8_t[]){ APISERVICE_OP_VALUE, 0x18,
                                       APISERVICE_VALUE_TYPE_BYTES, 0x02,
                                       0x00, 0xff },
                    6u);
}

static void test_get_and_set_through_the_handler(void)
{
    const uint8_t set[] = {
        APISERVICE_OP_SET, 0x01, 0x0d,
        't', 'e', 's', 't', '.', 'u', '8', '_', 'r', 'a', 'n', 'g', 'e',
        APISERVICE_VALUE_TYPE_U8, 0x01, 64,
    };
    const uint8_t set_out_of_range[] = {
        APISERVICE_OP_SET, 0x02, 0x0d,
        't', 'e', 's', 't', '.', 'u', '8', '_', 'r', 'a', 'n', 'g', 'e',
        APISERVICE_VALUE_TYPE_U8, 0x01, 101,
    };
    const uint8_t get[] = {
        APISERVICE_OP_GET, 0x03, 0x0d,
        't', 'e', 's', 't', '.', 'u', '8', '_', 'r', 'a', 'n', 'g', 'e',
    };
    const uint8_t get_module_count[] = {
        APISERVICE_OP_GET, 0x04, 0x18,
        'm', 'e', 't', 'a', '.', 's', 'c', 'h', 'e', 'm', 'a',
        '_', 'm', 'o', 'd', 'u', 'l', 'e', '_', 'c', 'o', 'u', 'n', 't',
    };
    const uint8_t cmd_module[] = {
        APISERVICE_OP_CMD, 0x05, 0x12,
        'm', 'e', 't', 'a', '.', 's', 'c', 'h', 'e', 'm', 'a',
        '_', 'm', 'o', 'd', 'u', 'l', 'e',
        APISERVICE_VALUE_TYPE_U8, 0x01, 0x01,
    };

    assert_response(set, sizeof(set),
                    (const uint8_t[]){ APISERVICE_OP_OK, 0x01 }, 2u);
    TEST_ASSERT_EQ_INT(64, apiservice_test_u8_range);
    assert_response(set_out_of_range, sizeof(set_out_of_range),
                    (const uint8_t[]){ APISERVICE_OP_ERROR, 0x02,
                                       APISERVICE_ERROR_INVALID_VALUE, 13,
                                       'a', 'b', 'o', 'v', 'e', ' ',
                                       'm', 'a', 'x', ' ', '1', '0', '0' },
                    17u);
    assert_response(get, sizeof(get),
                    (const uint8_t[]){ APISERVICE_OP_VALUE, 0x03,
                                       APISERVICE_VALUE_TYPE_U8, 0x01, 64 },
                    5u);
    assert_response(get_module_count, sizeof(get_module_count),
                    (const uint8_t[]){ APISERVICE_OP_VALUE, 0x04,
                                       APISERVICE_VALUE_TYPE_U8, 0x01, 2u },
                    5u);
    /* The contract entry table of the linker, sorted by namespace. */
    assert_response(cmd_module, sizeof(cmd_module),
                    (const uint8_t[]){ APISERVICE_OP_VALUE, 0x05,
                                       APISERVICE_VALUE_TYPE_BYTES, 22u,
                                       4u, 't', 'e', 's', 't',
                                       13u, 'b', 'i', 't', 'c', 'r', 'a', 'z',
                                       'e', '.', 't', 'e', 's', 't',
                                       0u, 1u, APISERVICE_TRUSTED_WRITE },
                    26u);
}

/* CMD through the handler, with the command entry table of the linker. */
static void test_cmd_through_the_handler(void)
{
    const uint8_t cmd[] = {
        APISERVICE_OP_CMD, 0x20, 0x10,
        't', 'e', 's', 't', '.', 'c', 'm', 'd', '_', 'u', '1', '6', '_', 'u',
        '3', '2',
        APISERVICE_VALUE_TYPE_U16, 0x02, 0x15, 0x00,
    };
    const uint8_t cmd_none[] = {
        APISERVICE_OP_CMD, 0x21, 0x0d,
        't', 'e', 's', 't', '.', 'c', 'm', 'd', '_', 'n', 'o', 'n', 'e',
    };

    assert_response(cmd, sizeof(cmd),
                    (const uint8_t[]){ APISERVICE_OP_VALUE, 0x20,
                                       APISERVICE_VALUE_TYPE_U32, 0x04,
                                       42, 0, 0, 0 },
                    8u);
    assert_response(cmd_none, sizeof(cmd_none),
                    (const uint8_t[]){ APISERVICE_OP_OK, 0x21 }, 2u);
}

int main(void)
{
    apiservice_test_reset();
    /* The firmware start-up call: gives the tables of the linker to the
     * registry. */
    apiservice_init();

    test_table_has_one_entry_per_registration_with_no_gaps();
    test_table_is_sorted_by_path();
    test_table_matches_the_hand_written_table();
    test_cmd_table_has_one_entry_per_registration_with_no_gaps();
    test_cmd_table_is_sorted_by_path();
    test_cmd_table_matches_the_hand_written_table();
    test_contract_table_matches_the_hand_written_table();
    test_path_in_both_tables();
    test_type_is_taken_from_the_c_type();
    test_apiservice_var_access();
    test_apiservice_range();
    test_apiservice_64_bit();
    test_apiservice_string_and_bytes();
    test_apiservice_debug();
    test_apiservice_state_fn();
    test_get_and_set_through_the_handler();
    test_new_types_through_the_handler();
    test_cmd_through_the_handler();
    return 0;
}

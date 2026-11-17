#include "test_support.h"
#include "control_test_table.h"
#include "controlservice.h"
#include "controlservice_meta.h"
#include "controlservice_registry.h"

/* The test paths, registered with the registration macros. This test is
 * linked with control_table.ld, so the linker builds the entry table from
 * these lines and from the one in controlservice_meta.c. The order here is not
 * the order of the table. */
CONTROL_VAR("test.u8_w", control_test_u8_w, W);
CONTROL_VAR("test.u8_rw", control_test_u8_rw, RW);
CONTROL_VAR("test.u8_r", control_test_u8_r, R);
CONTROL_FN("test.u64_fn", CONTROLSERVICE_VALUE_TYPE_U64,
           control_test_get_u64, control_test_set_u64);
CONTROL_RANGE("test.u8_range", control_test_u8_range, 10, 100);
CONTROL_VAR("test.bool_rw", control_test_bool_rw, RW);
CONTROL_FN("test.string_fn", CONTROLSERVICE_VALUE_TYPE_STRING,
           control_test_get_string, NULL);
CONTROL_VAR("test.i32_rw", control_test_i32_rw, RW);
CONTROL_RANGE("test.i16_range", control_test_i16_range, -500, 500);
CONTROL_DEBUG(dbg_var);
CONTROL_FN("test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
           control_test_get_error, control_test_set_error);
CONTROL_FN("test.u8_notify", CONTROLSERVICE_VALUE_TYPE_U8,
           control_test_get_notify, control_test_set_notify);

/* A static variable of every supported C type, to check the type lookup. */
static bool s_bool;
static uint8_t s_u8;
static int8_t s_i8;
static uint16_t s_u16;
static int16_t s_i16;
static uint32_t s_u32;
static int32_t s_i32;

extern const controlservice_entry_t g_controlservice_start[];
extern const controlservice_entry_t g_controlservice_end[];

static size_t table_count(void)
{
    return (size_t)(g_controlservice_end - g_controlservice_start);
}

static const controlservice_entry_t *find(const char *path)
{
    const controlservice_entry_t *entry =
        controlservice_find_entry((const uint8_t *)path,
                                  (uint8_t)strlen(path));
    TEST_ASSERT_TRUE(entry != NULL);
    return entry;
}

static void test_table_has_one_entry_per_registration_with_no_gaps(void)
{
    const size_t bytes = (size_t)((const char *)g_controlservice_end -
                                  (const char *)g_controlservice_start);

    /* 12 registrations above and meta.schema_modules. */
    TEST_ASSERT_EQ_INT(13u, table_count());
    TEST_ASSERT_EQ_INT(13u * sizeof(controlservice_entry_t), bytes);
    TEST_ASSERT_EQ_INT(control_test_table_count, table_count());

    /* A gap would show as an entry with no path or a wrong path_len. */
    for (size_t i = 0u; i < table_count(); i++) {
        const controlservice_entry_t *entry = &g_controlservice_start[i];

        TEST_ASSERT_TRUE(entry->path != NULL);
        TEST_ASSERT_EQ_INT(strlen(entry->path), entry->path_len);
        TEST_ASSERT_TRUE(entry->get_fn != NULL || entry->set_fn != NULL);
    }
}

static void test_table_is_sorted_by_path(void)
{
    for (size_t i = 1u; i < table_count(); i++) {
        TEST_ASSERT_TRUE(strcmp(g_controlservice_start[i - 1u].path,
                                g_controlservice_start[i].path) < 0);
    }
}

/* The hand-written table of the other tests is the reference: the macros must
 * give the same path, type and functions for every entry. */
static void test_table_matches_the_hand_written_table(void)
{
    for (size_t i = 0u; i < table_count(); i++) {
        const controlservice_entry_t *entry = &g_controlservice_start[i];
        const controlservice_entry_t *expected = &control_test_table[i];

        TEST_ASSERT_EQ_INT(0, strcmp(expected->path, entry->path));
        TEST_ASSERT_EQ_INT(expected->path_len, entry->path_len);
        TEST_ASSERT_EQ_INT(expected->type, entry->type);
        TEST_ASSERT_TRUE(expected->get_fn == entry->get_fn);
        TEST_ASSERT_TRUE(expected->set_fn == entry->set_fn);
    }
}

static void test_type_is_taken_from_the_c_type(void)
{
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_BOOL, CONTROLSERVICE_TYPE_OF(s_bool));
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_U8, CONTROLSERVICE_TYPE_OF(s_u8));
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_I8, CONTROLSERVICE_TYPE_OF(s_i8));
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_U16, CONTROLSERVICE_TYPE_OF(s_u16));
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_I16, CONTROLSERVICE_TYPE_OF(s_i16));
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_U32, CONTROLSERVICE_TYPE_OF(s_u32));
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_I32, CONTROLSERVICE_TYPE_OF(s_i32));

    TEST_ASSERT_TRUE(CONTROLSERVICE_VAR_GET_FN_OF(s_bool) == controlservice_get_var_bool);
    TEST_ASSERT_TRUE(CONTROLSERVICE_VAR_SET_FN_OF(s_i8) == controlservice_set_var_i8);
    TEST_ASSERT_TRUE(CONTROLSERVICE_VAR_GET_FN_OF(s_u16) == controlservice_get_var_u16);
    TEST_ASSERT_TRUE(CONTROLSERVICE_VAR_SET_FN_OF(s_u32) == controlservice_set_var_u32);
    TEST_ASSERT_TRUE(CONTROLSERVICE_RANGE_GET_FN_OF(s_i16) == controlservice_get_range_i16);
    TEST_ASSERT_TRUE(CONTROLSERVICE_RANGE_SET_FN_OF(s_i32) == controlservice_set_range_i32);
    TEST_ASSERT_TRUE(CONTROLSERVICE_RANGE_SET_FN_OF(s_u8) == controlservice_set_range_u8);

    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_BOOL, find("test.bool_rw")->type);
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_I32, find("test.i32_rw")->type);
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_I16, find("test.i16_range")->type);
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_U8, find("test.u8_range")->type);
}

static void test_control_var_access(void)
{
    const controlservice_entry_t *r = find("test.u8_r");
    const controlservice_entry_t *w = find("test.u8_w");
    const controlservice_entry_t *rw = find("test.u8_rw");

    TEST_ASSERT_TRUE(r->get_fn == controlservice_get_var_u8);
    TEST_ASSERT_TRUE(r->set_fn == NULL);
    TEST_ASSERT_TRUE(r->ctx == &control_test_u8_r);

    TEST_ASSERT_TRUE(w->get_fn == NULL);
    TEST_ASSERT_TRUE(w->set_fn == controlservice_set_var_u8);
    TEST_ASSERT_TRUE(w->ctx == &control_test_u8_w);

    TEST_ASSERT_TRUE(rw->get_fn == controlservice_get_var_u8);
    TEST_ASSERT_TRUE(rw->set_fn == controlservice_set_var_u8);
    TEST_ASSERT_TRUE(rw->ctx == &control_test_u8_rw);
}

static void test_control_range(void)
{
    const controlservice_entry_t *entry = find("test.i16_range");
    const controlservice_range_t *range = entry->ctx;
    controlservice_value_t value = {0};

    TEST_ASSERT_TRUE(range->var == &control_test_i16_range);
    TEST_ASSERT_TRUE(range->min == -500);
    TEST_ASSERT_TRUE(range->max == 500);

    control_test_i16_range = 3;
    value.i16 = 501;
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_ERROR_INVALID_VALUE,
                       entry->set_fn(entry->ctx, &value));
    value.i16 = -501;
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_ERROR_INVALID_VALUE,
                       entry->set_fn(entry->ctx, &value));
    TEST_ASSERT_EQ_INT(3, control_test_i16_range);
    value.i16 = -500;
    TEST_ASSERT_EQ_INT(0, entry->set_fn(entry->ctx, &value));
    TEST_ASSERT_EQ_INT(-500, control_test_i16_range);

    entry = find("test.u8_range");
    range = entry->ctx;
    TEST_ASSERT_TRUE(range->var == &control_test_u8_range);
    TEST_ASSERT_TRUE(range->min == 10);
    TEST_ASSERT_TRUE(range->max == 100);
    TEST_ASSERT_TRUE(entry->get_fn != NULL && entry->set_fn != NULL);
}

static void test_control_debug(void)
{
    const controlservice_entry_t *entry = find("debug.dbg_var");

    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_U8, entry->type);
    TEST_ASSERT_TRUE(entry->get_fn == controlservice_get_var_u8);
    TEST_ASSERT_TRUE(entry->set_fn == controlservice_set_var_u8);
    TEST_ASSERT_TRUE(entry->ctx == &dbg_var);
}

static void test_control_fn(void)
{
    const controlservice_entry_t *entry = find("test.u64_fn");

    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_U64, entry->type);
    TEST_ASSERT_TRUE(entry->get_fn == control_test_get_u64);
    TEST_ASSERT_TRUE(entry->set_fn == control_test_set_u64);
    TEST_ASSERT_TRUE(entry->ctx == NULL);

    entry = find("test.string_fn");
    TEST_ASSERT_TRUE(entry->get_fn == control_test_get_string);
    TEST_ASSERT_TRUE(entry->set_fn == NULL);
    TEST_ASSERT_TRUE(entry->ctx == NULL);

    entry = find("meta.schema_modules");
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_VALUE_TYPE_BYTES, entry->type);
    TEST_ASSERT_TRUE(entry->get_fn == controlservice_get_meta_schema_modules);
    TEST_ASSERT_TRUE(entry->set_fn == NULL);
    TEST_ASSERT_TRUE(entry->ctx == NULL);
}

static void assert_response(const uint8_t *request, uint16_t request_len,
                            const uint8_t *expected, uint16_t expected_len)
{
    uint8_t response[32];
    size_t response_len = 0u;

    TEST_ASSERT_TRUE(controlservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(expected_len, response_len);
    TEST_ASSERT_BYTES_EQ(expected, response, response_len);
}

static void test_get_and_set_through_the_handler(void)
{
    const uint8_t set[] = {
        CONTROLSERVICE_OP_SET, 0x01, 0x0d,
        't', 'e', 's', 't', '.', 'u', '8', '_', 'r', 'a', 'n', 'g', 'e',
        CONTROLSERVICE_VALUE_TYPE_U8, 0x01, 64,
    };
    const uint8_t set_out_of_range[] = {
        CONTROLSERVICE_OP_SET, 0x02, 0x0d,
        't', 'e', 's', 't', '.', 'u', '8', '_', 'r', 'a', 'n', 'g', 'e',
        CONTROLSERVICE_VALUE_TYPE_U8, 0x01, 101,
    };
    const uint8_t get[] = {
        CONTROLSERVICE_OP_GET, 0x03, 0x0d,
        't', 'e', 's', 't', '.', 'u', '8', '_', 'r', 'a', 'n', 'g', 'e',
    };
    const uint8_t get_schema_modules[] = {
        CONTROLSERVICE_OP_GET, 0x04, 0x13,
        'm', 'e', 't', 'a', '.', 's', 'c', 'h', 'e', 'm', 'a',
        '_', 'm', 'o', 'd', 'u', 'l', 'e', 's',
    };

    assert_response(set, sizeof(set),
                    (const uint8_t[]){ CONTROLSERVICE_OP_OK, 0x01 }, 2u);
    TEST_ASSERT_EQ_INT(64, control_test_u8_range);
    assert_response(set_out_of_range, sizeof(set_out_of_range),
                    (const uint8_t[]){ CONTROLSERVICE_OP_ERROR, 0x02,
                                       CONTROLSERVICE_ERROR_INVALID_VALUE, 13,
                                       '1', '0', '1', ' ', '>', ' ',
                                       'm', 'a', 'x', ' ', '1', '0', '0' },
                    17u);
    assert_response(get, sizeof(get),
                    (const uint8_t[]){ CONTROLSERVICE_OP_VALUE, 0x03,
                                       CONTROLSERVICE_VALUE_TYPE_U8, 0x01, 64 },
                    5u);
    assert_response(get_schema_modules, sizeof(get_schema_modules),
                    (const uint8_t[]){ CONTROLSERVICE_OP_VALUE, 0x04,
                                       CONTROLSERVICE_VALUE_TYPE_BYTES, 0x01, 0x00 },
                    5u);
}

int main(void)
{
    control_test_reset();
    /* The firmware start-up call: gives the table of the linker to the
     * registry. */
    controlservice_init();

    test_table_has_one_entry_per_registration_with_no_gaps();
    test_table_is_sorted_by_path();
    test_table_matches_the_hand_written_table();
    test_type_is_taken_from_the_c_type();
    test_control_var_access();
    test_control_range();
    test_control_debug();
    test_control_fn();
    test_get_and_set_through_the_handler();
    return 0;
}

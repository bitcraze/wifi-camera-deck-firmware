#include "test_support.h"
#include "app_config.h"
#include "controlservice_task_fake.h"
#include "control_test_table.h"
#include "controlservice.h"
#include "controlservice_notify.h"
#include "controlservice_registry.h"
#include "controlservice_value.h"

static void assert_control_response(const uint8_t *request,
                                    uint16_t request_len,
                                    const uint8_t *expected,
                                    uint16_t expected_len) {
    uint8_t response[300];
    size_t response_len = 99u;

    TEST_ASSERT_TRUE(controlservice_handle_request_message(request,
                                                           request_len,
                                                           response,
                                                           sizeof(response),
                                                           &response_len));
    TEST_ASSERT_EQ_INT(expected_len, response_len);
    TEST_ASSERT_BYTES_EQ(expected, response, response_len);
}

static void test_protocol_constants_match_wire_values(void) {
    TEST_ASSERT_EQ_INT(0x01, CONTROLSERVICE_OP_GET);
    TEST_ASSERT_EQ_INT(0x02, CONTROLSERVICE_OP_SET);
    TEST_ASSERT_EQ_INT(0x03, CONTROLSERVICE_OP_CMD);
    TEST_ASSERT_EQ_INT(0x80, CONTROLSERVICE_OP_OK);
    TEST_ASSERT_EQ_INT(0x81, CONTROLSERVICE_OP_VALUE);
    TEST_ASSERT_EQ_INT(0x82, CONTROLSERVICE_OP_ERROR);
    TEST_ASSERT_EQ_INT(0x01, CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    TEST_ASSERT_EQ_INT(0x02, CONTROLSERVICE_ERROR_UNKNOWN_OPERATION);
    TEST_ASSERT_EQ_INT(0x03, CONTROLSERVICE_ERROR_UNKNOWN_PATH);
    TEST_ASSERT_EQ_INT(0x04, CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    TEST_ASSERT_EQ_INT(0x05, CONTROLSERVICE_ERROR_INVALID_VALUE);
    TEST_ASSERT_EQ_INT(0x06, CONTROLSERVICE_ERROR_OPERATION_NOT_SUPPORTED);
    TEST_ASSERT_EQ_INT(0x08, CONTROLSERVICE_ERROR_BUSY);
    TEST_ASSERT_EQ_INT(0x09, CONTROLSERVICE_ERROR_INTERNAL_ERROR);
    TEST_ASSERT_EQ_INT(0x21, CONTROLSERVICE_VALUE_TYPE_BYTES);
    TEST_ASSERT_EQ_INT(0u, CONTROLSERVICE_VERSION_MAJOR);
    TEST_ASSERT_EQ_INT(0u, CONTROLSERVICE_VERSION_MINOR);
    TEST_ASSERT_EQ_INT(1u, CONTROLSERVICE_RX_CREDIT);
}

static void test_get_schema_modules_returns_empty_table_bytes_value(void) {
    const uint8_t request[] = {
        CONTROLSERVICE_OP_GET, 0x2a, 0x13,
        'm', 'e', 't', 'a', '.', 's', 'c', 'h', 'e', 'm', 'a',
        '_', 'm', 'o', 'd', 'u', 'l', 'e', 's',
    };
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_VALUE, 0x2a, CONTROLSERVICE_VALUE_TYPE_BYTES, 0x01, 0x00,
    };

    assert_control_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_get_unknown_path_returns_unknown_path_error(void) {
    const uint8_t request[] = {
        CONTROLSERVICE_OP_GET, 0x11, 0x09, 'a', 'p', 'p', '.', 's', 't', 'a', 't', 'e',
    };
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_ERROR, 0x11, CONTROLSERVICE_ERROR_UNKNOWN_PATH, 0x00,
    };

    assert_control_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_get_upper_case_path_is_valid_path_syntax(void) {
    const uint8_t request[] = {
        CONTROLSERVICE_OP_GET, 0x14, 0x09, 'A', 'p', 'p', '.', 'S', 't', 'A', 'T', 'E',
    };
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_ERROR, 0x14, CONTROLSERVICE_ERROR_UNKNOWN_PATH, 0x00,
    };

    assert_control_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_set_path_returns_unknown_path_error_without_control_schema(void) {
    const uint8_t request[] = {
        CONTROLSERVICE_OP_SET, 0x12, 0x09, 'a', 'p', 'p', '.', 's', 't', 'a', 't', 'e',
        0x01, 0x01, 0x01,
    };
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_ERROR, 0x12, CONTROLSERVICE_ERROR_UNKNOWN_PATH, 0x00,
    };

    assert_control_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_unknown_it_operation_returns_unknown_operation_error(void) {
    const uint8_t request[] = { 0x04, 0x44 };
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_ERROR,
        0x44,
        CONTROLSERVICE_ERROR_UNKNOWN_OPERATION,
        0x00,
    };

    assert_control_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_malformed_path_with_request_id_returns_malformed_error(void) {
    const uint8_t request[] = { CONTROLSERVICE_OP_GET, 0x55, 0x00 };
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_ERROR,
        0x55,
        CONTROLSERVICE_ERROR_MALFORMED_MESSAGE,
        0x00,
    };

    assert_control_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_too_short_message_has_no_response(void) {
    const uint8_t request[] = { CONTROLSERVICE_OP_GET };
    uint8_t response[8];
    size_t response_len = 99u;

    TEST_ASSERT_TRUE(!controlservice_handle_request_message(request,
                                                            sizeof(request),
                                                            response,
                                                            sizeof(response),
                                                            &response_len));
    TEST_ASSERT_EQ_INT(0, response_len);
}

/* Request builders and response checks for the tests below. */

static uint16_t make_get(uint8_t *request, uint8_t request_id, const char *path) {
    const size_t path_len = strlen(path);

    request[0] = CONTROLSERVICE_OP_GET;
    request[1] = request_id;
    request[2] = (uint8_t)path_len;
    memcpy(&request[3], path, path_len);
    return (uint16_t)(3u + path_len);
}

static uint16_t make_set(uint8_t *request, uint8_t request_id, const char *path,
                         uint8_t type, const uint8_t *data, uint8_t data_len) {
    uint16_t len = make_get(request, request_id, path);

    request[0] = CONTROLSERVICE_OP_SET;
    request[len++] = type;
    request[len++] = data_len;
    if (data_len > 0u) {
        memcpy(&request[len], data, data_len);
    }
    return (uint16_t)(len + data_len);
}

static void expect_error_detail(const uint8_t *request, uint16_t request_len,
                                uint8_t error_code, const char *detail) {
    uint8_t expected[300];
    const size_t detail_len = strlen(detail);

    expected[0] = CONTROLSERVICE_OP_ERROR;
    expected[1] = request[1];
    expected[2] = error_code;
    expected[3] = (uint8_t)detail_len;
    memcpy(&expected[4], detail, detail_len);
    assert_control_response(request, request_len, expected,
                            (uint16_t)(4u + detail_len));
}

static void expect_error(const uint8_t *request, uint16_t request_len,
                         uint8_t error_code) {
    expect_error_detail(request, request_len, error_code, "");
}

static void expect_ok(const uint8_t *request, uint16_t request_len) {
    const uint8_t expected[] = { CONTROLSERVICE_OP_OK, request[1] };

    assert_control_response(request, request_len, expected, sizeof(expected));
}

static void expect_get_value(uint8_t request_id, const char *path, uint8_t type,
                             const uint8_t *data, uint8_t data_len) {
    uint8_t request[300];
    uint8_t expected[300];
    const uint16_t request_len = make_get(request, request_id, path);

    expected[0] = CONTROLSERVICE_OP_VALUE;
    expected[1] = request_id;
    expected[2] = type;
    expected[3] = data_len;
    if (data_len > 0u) {
        memcpy(&expected[4], data, data_len);
    }
    assert_control_response(request, request_len, expected,
                            (uint16_t)(4u + data_len));
}

static void expect_get_error(uint8_t request_id, const char *path,
                             uint8_t error_code) {
    uint8_t request[300];

    expect_error(request, make_get(request, request_id, path), error_code);
}

static void expect_set_ok(uint8_t request_id, const char *path, uint8_t type,
                          const uint8_t *data, uint8_t data_len) {
    uint8_t request[600];

    expect_ok(request, make_set(request, request_id, path, type, data, data_len));
}

static void expect_set_error_detail(uint8_t request_id, const char *path,
                                    uint8_t type, const uint8_t *data,
                                    uint8_t data_len, uint8_t error_code,
                                    const char *detail) {
    uint8_t request[600];

    expect_error_detail(request,
                        make_set(request, request_id, path, type, data, data_len),
                        error_code, detail);
}

static void expect_set_error(uint8_t request_id, const char *path, uint8_t type,
                             const uint8_t *data, uint8_t data_len,
                             uint8_t error_code) {
    expect_set_error_detail(request_id, path, type, data, data_len, error_code,
                            "");
}

/* Registry */

static void test_no_table_answers_unknown_path(void) {
    const uint8_t one = 1u;

    expect_get_error(0x01, "meta.schema_modules",
                     CONTROLSERVICE_ERROR_UNKNOWN_PATH);
    expect_get_error(0x02, "test.u8_rw", CONTROLSERVICE_ERROR_UNKNOWN_PATH);
    expect_set_error(0x03, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U8, &one, 1u,
                     CONTROLSERVICE_ERROR_UNKNOWN_PATH);
    TEST_ASSERT_TRUE(controlservice_find_entry(
                         (const uint8_t *)"test.u8_rw", 10u) == NULL);
}

static void test_registry_find_matches_the_whole_path(void) {
    const controlservice_entry_t *entry;

    control_test_use_table();
    entry = controlservice_find_entry((const uint8_t *)"test.u8_rw", 10u);
    TEST_ASSERT_TRUE(entry != NULL);
    TEST_ASSERT_TRUE(entry->ctx == &control_test_u8_rw);
    /* A prefix of a path and a path with a known prefix are not the path. */
    TEST_ASSERT_TRUE(controlservice_find_entry(
                         (const uint8_t *)"test.u8_r", 9u)->ctx ==
                     &control_test_u8_r);
    TEST_ASSERT_TRUE(controlservice_find_entry(
                         (const uint8_t *)"test.u8_", 8u) == NULL);
    TEST_ASSERT_TRUE(controlservice_find_entry(
                         (const uint8_t *)"test.u8_rwx", 11u) == NULL);
    TEST_ASSERT_TRUE(controlservice_find_entry(
                         (const uint8_t *)"Test.u8_rw", 10u) == NULL);
}

/* GET */

static void test_get_encodes_each_type(void) {
    control_test_use_table();

    control_test_u8_rw = 0xa5u;
    expect_get_value(0x20, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 0xa5 }, 1u);

    control_test_bool_rw = true;
    expect_get_value(0x21, "test.bool_rw", CONTROLSERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 0x01 }, 1u);
    control_test_bool_rw = false;
    expect_get_value(0x22, "test.bool_rw", CONTROLSERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 0x00 }, 1u);

    control_test_i32_rw = -2; /* 0xfffffffe */
    expect_get_value(0x23, "test.i32_rw", CONTROLSERVICE_VALUE_TYPE_I32,
                     (const uint8_t[]){ 0xfe, 0xff, 0xff, 0xff }, 4u);
    control_test_i32_rw = 0x12345678;
    expect_get_value(0x24, "test.i32_rw", CONTROLSERVICE_VALUE_TYPE_I32,
                     (const uint8_t[]){ 0x78, 0x56, 0x34, 0x12 }, 4u);

    control_test_i16_range = -500; /* 0xfe0c */
    expect_get_value(0x25, "test.i16_range", CONTROLSERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 0x0c, 0xfe }, 2u);

    control_test_u8_range = 50u;
    expect_get_value(0x26, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 50 }, 1u);

    control_test_u64 = 0x0102030405060708u;
    expect_get_value(0x27, "test.u64_fn", CONTROLSERVICE_VALUE_TYPE_U64,
                     (const uint8_t[]){ 0x08, 0x07, 0x06, 0x05,
                                        0x04, 0x03, 0x02, 0x01 }, 8u);

    control_test_u8_r = 7u;
    expect_get_value(0x28, "test.u8_r", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 7 }, 1u);

    dbg_var = 9u;
    expect_get_value(0x29, "debug.dbg_var", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 9 }, 1u);
}

static void test_get_echoes_request_id(void) {
    control_test_use_table();
    control_test_u8_rw = 3u;
    expect_get_value(0x00, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 3 }, 1u);
    expect_get_value(0xff, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 3 }, 1u);
}

static void test_get_write_only_path_is_not_supported(void) {
    control_test_use_table();
    expect_get_error(0x30, "test.u8_w",
                     CONTROLSERVICE_ERROR_OPERATION_NOT_SUPPORTED);
}

static void test_get_malformed_path(void) {
    control_test_use_table();
    expect_get_error(0x31, "", CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x32, "test.u8-rw", CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x33, "test u8_rw", CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x34, "test.u8_rw.", CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x35, ".test.u8_rw", CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x36, "test..u8_rw", CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x37, "test._u8_rw", CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);

    /* No path at all, and a path_len that runs past the end of the message. */
    const uint8_t no_path[] = { CONTROLSERVICE_OP_GET, 0x38 };
    expect_error(no_path, sizeof(no_path),
                 CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    const uint8_t truncated[] = { CONTROLSERVICE_OP_GET, 0x39, 0x0a, 't', 'e' };
    expect_error(truncated, sizeof(truncated),
                 CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    /* An embedded NUL byte. */
    const uint8_t with_nul[] = { CONTROLSERVICE_OP_GET, 0x3a, 0x03, 'a', 0, 'b' };
    expect_error(with_nul, sizeof(with_nul),
                 CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
}

static void test_get_trailing_bytes_after_path(void) {
    uint8_t request[32];
    uint16_t request_len;

    control_test_use_table();
    request_len = make_get(request, 0x3b, "test.u8_rw");
    request[request_len++] = 0x00;
    expect_error(request, request_len, CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
}

static void test_get_string_that_fits_and_that_does_not_fit(void) {
    uint8_t request[32];
    uint8_t response[64];
    size_t response_len = 0u;
    const uint16_t request_len = make_get(request, 0x40, "test.string_fn");

    control_test_use_table();

    /* A VALUE response is 4 bytes plus the value: 60 bytes fill a capacity
     * of 64 exactly. */
    control_test_string_len = 60u;
    TEST_ASSERT_TRUE(controlservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(64u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             CONTROLSERVICE_OP_VALUE, 0x40,
                             CONTROLSERVICE_VALUE_TYPE_STRING, 60u, 'a', 'a' }),
                         response, 6u);
    TEST_ASSERT_EQ_INT('a', response[63]);

    /* One byte more does not fit. */
    control_test_string_len = 61u;
    TEST_ASSERT_TRUE(controlservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(4u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             CONTROLSERVICE_OP_ERROR, 0x40,
                             CONTROLSERVICE_ERROR_INTERNAL_ERROR, 0x00 }),
                         response, 4u);

    /* An empty string, and the longest value a TLV can hold. */
    control_test_string_len = 0u;
    expect_get_value(0x41, "test.string_fn", CONTROLSERVICE_VALUE_TYPE_STRING,
                     NULL, 0u);
    control_test_string_len = 255u;
    uint8_t longest[255];
    memset(longest, 'a', sizeof(longest));
    expect_get_value(0x42, "test.string_fn", CONTROLSERVICE_VALUE_TYPE_STRING,
                     longest, sizeof(longest));
}

static void test_error_response_fits_in_the_smallest_capacity(void) {
    uint8_t request[32];
    uint8_t response[4];
    size_t response_len = 0u;
    const uint16_t request_len = make_get(request, 0x43, "test.u8_rw");

    control_test_use_table();
    /* VALUE u8 is 5 bytes, so 4 bytes of capacity gives internal_error. */
    TEST_ASSERT_TRUE(controlservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(4u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             CONTROLSERVICE_OP_ERROR, 0x43,
                             CONTROLSERVICE_ERROR_INTERNAL_ERROR, 0x00 }),
                         response, 4u);
}

static void test_get_function_error_is_sent_unchanged(void) {
    control_test_use_table();

    control_test_error_code = CONTROLSERVICE_ERROR_BUSY;
    expect_get_error(0x44, "test.error_fn", CONTROLSERVICE_ERROR_BUSY);
    control_test_error_code = CONTROLSERVICE_ERROR_INTERNAL_ERROR;
    expect_get_error(0x45, "test.error_fn", CONTROLSERVICE_ERROR_INTERNAL_ERROR);
    TEST_ASSERT_EQ_INT(2u, control_test_error_get_calls);

    control_test_error_code = 0u;
    control_test_error_value = 0x5au;
    expect_get_value(0x46, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 0x5a }, 1u);
}

/* SET */

static void test_set_changes_the_variable_and_get_returns_it(void) {
    control_test_use_table();

    expect_set_ok(0x50, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 42 }, 1u);
    TEST_ASSERT_EQ_INT(42, control_test_u8_rw);
    expect_get_value(0x51, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 42 }, 1u);

    expect_set_ok(0x52, "test.bool_rw", CONTROLSERVICE_VALUE_TYPE_BOOL,
                  (const uint8_t[]){ 0x01 }, 1u);
    TEST_ASSERT_TRUE(control_test_bool_rw);
    expect_get_value(0x53, "test.bool_rw", CONTROLSERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 0x01 }, 1u);

    expect_set_ok(0x54, "test.i32_rw", CONTROLSERVICE_VALUE_TYPE_I32,
                  (const uint8_t[]){ 0x00, 0x00, 0x00, 0x80 }, 4u);
    TEST_ASSERT_TRUE(control_test_i32_rw == INT32_MIN);
    expect_get_value(0x55, "test.i32_rw", CONTROLSERVICE_VALUE_TYPE_I32,
                     (const uint8_t[]){ 0x00, 0x00, 0x00, 0x80 }, 4u);

    expect_set_ok(0x56, "debug.dbg_var", CONTROLSERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 200 }, 1u);
    TEST_ASSERT_EQ_INT(200, dbg_var);
}

static void test_set_read_only_path_is_not_supported(void) {
    control_test_use_table();
    expect_set_error(0x57, "test.u8_r", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 99 }, 1u,
                     CONTROLSERVICE_ERROR_OPERATION_NOT_SUPPORTED);
    TEST_ASSERT_EQ_INT(7, control_test_u8_r);
    /* Not supported is reported before the value type is looked at. */
    expect_set_error(0x58, "test.u8_r", CONTROLSERVICE_VALUE_TYPE_U16,
                     (const uint8_t[]){ 99, 0 }, 2u,
                     CONTROLSERVICE_ERROR_OPERATION_NOT_SUPPORTED);
    expect_set_error(0x59, "meta.schema_modules", CONTROLSERVICE_VALUE_TYPE_BYTES,
                     (const uint8_t[]){ 0 }, 1u,
                     CONTROLSERVICE_ERROR_OPERATION_NOT_SUPPORTED);
}

static void test_set_write_only_path(void) {
    control_test_use_table();
    expect_set_ok(0x5a, "test.u8_w", CONTROLSERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 77 }, 1u);
    TEST_ASSERT_EQ_INT(77, control_test_u8_w);
}

static void test_set_wrong_value_type(void) {
    control_test_use_table();
    /* No implicit widening or narrowing, and no change of signedness. */
    expect_set_error_detail(0x60, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U16,
                     (const uint8_t[]){ 5, 0 }, 2u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got u16");
    expect_set_error_detail(0x61, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_I8,
                     (const uint8_t[]){ 5 }, 1u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got i8");
    expect_set_error_detail(0x62, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 1 }, 1u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got bool");
    expect_set_error_detail(0x63, "test.i32_rw", CONTROLSERVICE_VALUE_TYPE_U32,
                     (const uint8_t[]){ 5, 0, 0, 0 }, 4u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected i32, got u32");
    expect_set_error_detail(0x64, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_STRING,
                     (const uint8_t[]){ '5' }, 1u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got string");
    expect_set_error_detail(0x65, "test.u64_fn", CONTROLSERVICE_VALUE_TYPE_I64,
                     (const uint8_t[]){ 1, 2, 3, 4, 5, 6, 7, 8 }, 8u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u64, got i64");
    TEST_ASSERT_EQ_INT(1, control_test_u8_rw);
    TEST_ASSERT_EQ_INT(0, control_test_i32_rw);
    TEST_ASSERT_TRUE(control_test_u64 == 0u);
}

static void test_set_null_value_is_unsupported_not_malformed(void) {
    control_test_use_table();
    expect_set_error_detail(0x66, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_NULL, NULL, 0u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got null");
    TEST_ASSERT_EQ_INT(1, control_test_u8_rw);
}

static void test_set_range(void) {
    control_test_use_table();

    /* test.u8_range: 10 to 100, starts at 50. */
    expect_set_error_detail(0x70, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 9 }, 1u,
                     CONTROLSERVICE_ERROR_INVALID_VALUE,
                            "9 < min 10");
    expect_set_error_detail(0x71, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 101 }, 1u,
                     CONTROLSERVICE_ERROR_INVALID_VALUE,
                            "101 > max 100");
    expect_set_error_detail(0x72, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 255 }, 1u,
                     CONTROLSERVICE_ERROR_INVALID_VALUE,
                            "255 > max 100");
    TEST_ASSERT_EQ_INT(50, control_test_u8_range);
    expect_set_ok(0x73, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 10 }, 1u);
    TEST_ASSERT_EQ_INT(10, control_test_u8_range);
    expect_set_ok(0x74, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 100 }, 1u);
    TEST_ASSERT_EQ_INT(100, control_test_u8_range);

    /* test.i16_range: -500 to 500, starts at 0. -501 is 0xfe0b. */
    expect_set_error_detail(0x75, "test.i16_range", CONTROLSERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 0x0b, 0xfe }, 2u,
                     CONTROLSERVICE_ERROR_INVALID_VALUE,
                            "-501 < min -500");
    expect_set_error_detail(0x76, "test.i16_range", CONTROLSERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 0xf5, 0x01 }, 2u, /* 501 */
                     CONTROLSERVICE_ERROR_INVALID_VALUE,
                            "501 > max 500");
    TEST_ASSERT_EQ_INT(0, control_test_i16_range);
    expect_set_ok(0x77, "test.i16_range", CONTROLSERVICE_VALUE_TYPE_I16,
                  (const uint8_t[]){ 0x0c, 0xfe }, 2u); /* -500 */
    TEST_ASSERT_EQ_INT(-500, control_test_i16_range);
    expect_set_ok(0x78, "test.i16_range", CONTROLSERVICE_VALUE_TYPE_I16,
                  (const uint8_t[]){ 0xf4, 0x01 }, 2u); /* 500 */
    TEST_ASSERT_EQ_INT(500, control_test_i16_range);
}

static void test_set_u64_through_functions(void) {
    control_test_use_table();
    expect_set_ok(0x79, "test.u64_fn", CONTROLSERVICE_VALUE_TYPE_U64,
                  (const uint8_t[]){ 0xef, 0xcd, 0xab, 0x89,
                                     0x67, 0x45, 0x23, 0x01 }, 8u);
    TEST_ASSERT_TRUE(control_test_u64 == 0x0123456789abcdefu);
    expect_get_value(0x7a, "test.u64_fn", CONTROLSERVICE_VALUE_TYPE_U64,
                     (const uint8_t[]){ 0xef, 0xcd, 0xab, 0x89,
                                        0x67, 0x45, 0x23, 0x01 }, 8u);
}

static void test_set_function_error_is_sent_unchanged(void) {
    static const uint8_t codes[] = {
        CONTROLSERVICE_ERROR_INVALID_VALUE,
        CONTROLSERVICE_ERROR_BUSY,
        CONTROLSERVICE_ERROR_INTERNAL_ERROR,
    };

    control_test_use_table();
    for (size_t i = 0u; i < sizeof(codes); i++) {
        control_test_error_code = codes[i];
        expect_set_error((uint8_t)(0x80u + i), "test.error_fn",
                         CONTROLSERVICE_VALUE_TYPE_U8, (const uint8_t[]){ 5 }, 1u,
                         codes[i]);
    }
    TEST_ASSERT_EQ_INT(3u, control_test_error_set_calls);
    TEST_ASSERT_EQ_INT(0, control_test_error_value);

    control_test_error_code = 0u;
    expect_set_ok(0x83, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 5 }, 1u);
    TEST_ASSERT_EQ_INT(5, control_test_error_value);
}

static void test_set_malformed_value(void) {
    uint8_t request[64];
    uint16_t request_len;

    control_test_use_table();

    /* Fixed-size types with the wrong len. */
    expect_set_error(0x90, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 1, 2 }, 2u,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x91, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U8, NULL, 0u,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x92, "test.i32_rw", CONTROLSERVICE_VALUE_TYPE_I32,
                     (const uint8_t[]){ 1, 2, 3 }, 3u,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x93, "test.i16_range", CONTROLSERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 1 }, 1u,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x94, "test.u64_fn", CONTROLSERVICE_VALUE_TYPE_U64,
                     (const uint8_t[]){ 1, 2, 3, 4 }, 4u,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x95, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_NULL,
                     (const uint8_t[]){ 0 }, 1u,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);

    /* A bool other than 0 and 1. */
    expect_set_error(0x96, "test.bool_rw", CONTROLSERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 2 }, 1u,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    TEST_ASSERT_TRUE(!control_test_bool_rw);

    /* A string with an embedded NUL byte. */
    expect_set_error(0x97, "test.string_fn", CONTROLSERVICE_VALUE_TYPE_STRING,
                     (const uint8_t[]){ 'a', 0, 'b' }, 3u,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);

    /* A len that runs past the end of the message. */
    request_len = make_set(request, 0x98, "test.u8_rw",
                           CONTROLSERVICE_VALUE_TYPE_U8, (const uint8_t[]){ 1 }, 1u);
    request[request_len - 2u] = 2u;
    expect_error(request, request_len, CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);

    /* Missing value, and a value with only its type byte. */
    request_len = make_get(request, 0x99, "test.u8_rw");
    request[0] = CONTROLSERVICE_OP_SET;
    expect_error(request, request_len, CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    request[request_len++] = CONTROLSERVICE_VALUE_TYPE_U8;
    expect_error(request, request_len, CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);

    /* Trailing bytes after the value. */
    request_len = make_set(request, 0x9a, "test.u8_rw",
                           CONTROLSERVICE_VALUE_TYPE_U8, (const uint8_t[]){ 1 }, 1u);
    request[request_len++] = 0x00;
    expect_error(request, request_len, CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);

    /* A malformed message is reported before the path is looked up. */
    expect_set_error(0x9b, "no.such_path", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 1, 2 }, 2u,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);

    TEST_ASSERT_EQ_INT(1, control_test_u8_rw);
}

static void test_set_unknown_path(void) {
    control_test_use_table();
    expect_set_error(0x9c, "no.such_path", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 1 }, 1u,
                     CONTROLSERVICE_ERROR_UNKNOWN_PATH);
    expect_get_error(0x9d, "no.such_path", CONTROLSERVICE_ERROR_UNKNOWN_PATH);
}

/* Other operations */

static void test_cmd_returns_unknown_operation_error(void) {
    const uint8_t with_path[] = {
        CONTROLSERVICE_OP_CMD, 0x13, 0x09, 'a', 'p', 'p', '.', 'r', 'e', 's', 'e', 't',
    };
    /* A registered path, with an argument. */
    const uint8_t with_known_path[] = {
        CONTROLSERVICE_OP_CMD, 0x14, 0x0a,
        't', 'e', 's', 't', '.', 'u', '8', '_', 'r', 'w',
        CONTROLSERVICE_VALUE_TYPE_U8, 0x01, 0x05,
    };
    /* The rest of the message is not parsed, so it may be malformed. */
    const uint8_t header_only[] = { CONTROLSERVICE_OP_CMD, 0x15 };
    const uint8_t empty_path[] = { CONTROLSERVICE_OP_CMD, 0x16, 0x00 };
    const uint8_t truncated_path[] = { CONTROLSERVICE_OP_CMD, 0x17, 0x09, 'a' };

    control_test_use_table();
    expect_error(with_path, sizeof(with_path),
                 CONTROLSERVICE_ERROR_UNKNOWN_OPERATION);
    expect_error(with_known_path, sizeof(with_known_path),
                 CONTROLSERVICE_ERROR_UNKNOWN_OPERATION);
    expect_error(header_only, sizeof(header_only),
                 CONTROLSERVICE_ERROR_UNKNOWN_OPERATION);
    expect_error(empty_path, sizeof(empty_path),
                 CONTROLSERVICE_ERROR_UNKNOWN_OPERATION);
    expect_error(truncated_path, sizeof(truncated_path),
                 CONTROLSERVICE_ERROR_UNKNOWN_OPERATION);
    TEST_ASSERT_EQ_INT(1, control_test_u8_rw);
}

/* The control task. Requests go through controlservice_submit_request() and
 * the task, and the response through the response handler of the task fake.
 * Each test runs the task until it blocks, so the Control Service is idle for
 * the next test. */

/* The capacity that the runtime passes: the payload that the Crazyflie
 * negotiates. */
#define TASK_TEST_CAPACITY 64u

static void test_submit_before_start_is_refused(void) {
    const uint8_t request[] = { CONTROLSERVICE_OP_GET, 0x01, 0x01, 'a' };

    TEST_ASSERT_TRUE(!controlservice_submit_request(request, sizeof(request),
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.notifications);
}

static void test_start_creates_the_control_task(void) {
    controlservice_start();
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.tasks_created);
    TEST_ASSERT_EQ_INT(TASK_PRIORITY_CONTROL, g_controlservice_task_fake.priority);
    /* The task waits for the first request. */
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.response_calls);
}

static void test_submit_without_response_handler_is_refused(void) {
    const uint8_t request[] = { CONTROLSERVICE_OP_GET, 0x01, 0x01, 'a' };

    TEST_ASSERT_TRUE(!controlservice_submit_request(request, sizeof(request),
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.notifications);

    /* Removing the handler refuses requests again. */
    controlservice_set_response_handler(controlservice_task_fake_response_handler);
    controlservice_set_response_handler(NULL);
    TEST_ASSERT_TRUE(!controlservice_submit_request(request, sizeof(request),
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.notifications);
}

/* Submit one request, run the task and check that exactly one response was
 * submitted. Returns the response length. */
static size_t submit_and_run(const uint8_t *request, uint16_t request_len,
                             size_t capacity) {
    const uint32_t calls = g_controlservice_task_fake.response_calls;

    TEST_ASSERT_TRUE(controlservice_submit_request(request, request_len,
                                                   capacity));
    TEST_ASSERT_EQ_INT(calls, g_controlservice_task_fake.response_calls);
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(calls + 1u, g_controlservice_task_fake.response_calls);
    return g_controlservice_task_fake.response_len;
}

static void task_expect(const uint8_t *request, uint16_t request_len,
                        const uint8_t *expected, uint16_t expected_len) {
    TEST_ASSERT_EQ_INT(expected_len,
                       submit_and_run(request, request_len, TASK_TEST_CAPACITY));
    TEST_ASSERT_BYTES_EQ(expected, g_controlservice_task_fake.response,
                         expected_len);
}

static void task_expect_error(const uint8_t *request, uint16_t request_len,
                              uint8_t error_code) {
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_ERROR, request[1], error_code, 0x00,
    };

    task_expect(request, request_len, expected, sizeof(expected));
}

static void task_set_u8_ok(uint8_t request_id, const char *path, uint8_t value) {
    uint8_t request[64];
    const uint8_t expected[] = { CONTROLSERVICE_OP_OK, request_id };

    task_expect(request,
                make_set(request, request_id, path,
                         CONTROLSERVICE_VALUE_TYPE_U8, &value, 1u),
                expected, sizeof(expected));
}

static void task_get_u8(uint8_t request_id, const char *path, uint8_t value) {
    uint8_t request[64];
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_VALUE, request_id, CONTROLSERVICE_VALUE_TYPE_U8, 1u, value,
    };

    task_expect(request, make_get(request, request_id, path),
                expected, sizeof(expected));
}

static void test_set_response_handler_receives_the_response(void) {
    const uint8_t cmd[] = { CONTROLSERVICE_OP_CMD, 0x9f };

    controlservice_set_response_handler(controlservice_task_fake_response_handler);
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.response_calls);
    task_expect_error(cmd, sizeof(cmd), CONTROLSERVICE_ERROR_UNKNOWN_OPERATION);
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.response_calls);
}

static void test_task_copies_the_request(void) {
    uint8_t request[64];
    const uint16_t request_len = make_get(request, 0xa0, "test.u8_rw");
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_VALUE, 0xa0, CONTROLSERVICE_VALUE_TYPE_U8, 1u, 0x11,
    };

    control_test_use_table();
    control_test_u8_rw = 0x11u;
    TEST_ASSERT_TRUE(controlservice_submit_request(request, request_len,
                                                   TASK_TEST_CAPACITY));
    /* The request is only borrowed for the call. */
    memset(request, 0xff, sizeof(request));
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(sizeof(expected), g_controlservice_task_fake.response_len);
    TEST_ASSERT_BYTES_EQ(expected, g_controlservice_task_fake.response,
                         sizeof(expected));
}

static void test_task_refuses_a_second_request_until_the_first_is_handled(void) {
    uint8_t first[64];
    uint8_t second[64];
    const uint16_t first_len = make_get(first, 0xa1, "test.u8_rw");
    const uint16_t second_len = make_get(second, 0xa2, "test.u8_r");
    const uint32_t calls = g_controlservice_task_fake.response_calls;

    control_test_use_table();
    control_test_u8_rw = 1u;
    control_test_u8_r = 2u;
    TEST_ASSERT_TRUE(controlservice_submit_request(first, first_len,
                                                   TASK_TEST_CAPACITY));
    TEST_ASSERT_TRUE(!controlservice_submit_request(second, second_len,
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.notifications);

    /* Only the first request is answered. */
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(calls + 1u, g_controlservice_task_fake.response_calls);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             CONTROLSERVICE_OP_VALUE, 0xa1,
                             CONTROLSERVICE_VALUE_TYPE_U8, 1u, 1u }),
                         g_controlservice_task_fake.response, 5u);

    /* After the response, the next request is accepted. */
    task_expect(second, second_len,
                ((const uint8_t[]){ CONTROLSERVICE_OP_VALUE, 0xa2,
                                    CONTROLSERVICE_VALUE_TYPE_U8, 1u, 2u }),
                5u);
}

static void test_task_answers_every_request_once(void) {
    uint8_t request[64];
    uint16_t request_len;
    const uint8_t too_short[] = { CONTROLSERVICE_OP_GET };
    const uint8_t cmd[] = { CONTROLSERVICE_OP_CMD, 0xa5 };

    control_test_use_table();
    request_len = make_get(request, 0xa3, "no.such_path");
    task_expect_error(request, request_len, CONTROLSERVICE_ERROR_UNKNOWN_PATH);
    request_len = make_get(request, 0xa4, "test.u8_rw.");
    task_expect_error(request, request_len, CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);
    task_expect_error(cmd, sizeof(cmd), CONTROLSERVICE_ERROR_UNKNOWN_OPERATION);
    control_test_error_code = CONTROLSERVICE_ERROR_BUSY;
    request_len = make_get(request, 0xa6, "test.error_fn");
    task_expect_error(request, request_len, CONTROLSERVICE_ERROR_BUSY);
    control_test_error_code = 0u;

    /* A request without a request_id cannot be answered. The response has
     * length 0, so that the runtime releases the RX slot. */
    TEST_ASSERT_EQ_INT(0u, submit_and_run(too_short, sizeof(too_short),
                                          TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(0u, submit_and_run(too_short, 0u, TASK_TEST_CAPACITY));

    /* The service still works after the errors. */
    task_set_u8_ok(0xa7, "test.u8_rw", 5u);
    task_get_u8(0xa8, "test.u8_rw", 5u);
}

static void test_task_notification_without_request_gives_no_response(void) {
    const uint32_t calls = g_controlservice_task_fake.response_calls;

    g_controlservice_task_fake.notifications = 1u;
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(calls, g_controlservice_task_fake.response_calls);
}

/* A SET request that fills the request buffer exactly: a long path and a
 * string value. One byte more is refused. */
static void test_task_request_buffer_size(void) {
    uint8_t request[CONTROLSERVICE_MAX_MESSAGE_BYTES + 1u];
    uint16_t len = 0u;
    const uint8_t path_len = (uint8_t)((CONTROLSERVICE_MAX_MESSAGE_BYTES - 5u) / 2u);
    const uint8_t value_len =
        (uint8_t)(CONTROLSERVICE_MAX_MESSAGE_BYTES - 5u - path_len);

    control_test_use_table();
    request[len++] = CONTROLSERVICE_OP_SET;
    request[len++] = 0xb0;
    request[len++] = path_len;
    memcpy(&request[len], "test.", 5u);
    memset(&request[len + 5u], 'x', path_len - 5u);
    len = (uint16_t)(len + path_len);
    request[len++] = CONTROLSERVICE_VALUE_TYPE_STRING;
    request[len++] = value_len;
    memset(&request[len], 'v', value_len);
    len = (uint16_t)(len + value_len);
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_MAX_MESSAGE_BYTES, len);

    task_expect_error(request, len, CONTROLSERVICE_ERROR_UNKNOWN_PATH);

    request[len] = 0u;
    TEST_ASSERT_TRUE(!controlservice_submit_request(request, len + 1u,
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_TRUE(!controlservice_submit_request(NULL, 0u,
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.notifications);
    task_get_u8(0xb1, "test.u8_rw", 1u);
}

/* The response is limited by the capacity that comes with the request, and
 * by the response buffer. A VALUE response is 4 bytes plus the value. */
static void test_task_response_capacity(void) {
    uint8_t request[64];
    const uint16_t u8_len = make_get(request, 0xb2, "test.u8_rw");
    const uint8_t internal_error[] = {
        CONTROLSERVICE_OP_ERROR, 0xb2, CONTROLSERVICE_ERROR_INTERNAL_ERROR, 0x00,
    };

    control_test_use_table();
    /* VALUE u8 is 5 bytes. */
    TEST_ASSERT_EQ_INT(4u, submit_and_run(request, u8_len, 4u));
    TEST_ASSERT_BYTES_EQ(internal_error, g_controlservice_task_fake.response, 4u);
    TEST_ASSERT_EQ_INT(5u, submit_and_run(request, u8_len, 5u));

    /* A capacity larger than the response buffer is limited to it. */
    const uint16_t string_len = make_get(request, 0xb3, "test.string_fn");
    control_test_string_len = CONTROLSERVICE_MAX_MESSAGE_BYTES - 4u;
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_MAX_MESSAGE_BYTES,
                       submit_and_run(request, string_len, 1000u));
    TEST_ASSERT_EQ_INT('a', g_controlservice_task_fake.response[
                                CONTROLSERVICE_MAX_MESSAGE_BYTES - 1u]);
    control_test_string_len = CONTROLSERVICE_MAX_MESSAGE_BYTES - 3u;
    TEST_ASSERT_EQ_INT(4u, submit_and_run(request, string_len, 1000u));
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_ERROR_INTERNAL_ERROR,
                       g_controlservice_task_fake.response[2]);
}

/* SET followed by GET on the same path, many times, while the request_id
 * wraps. */
static void test_task_request_sequence_and_request_id_wrap(void) {
    uint8_t request_id = 0xf0u;

    control_test_use_table();
    for (unsigned int i = 0u; i < 40u; i++) {
        const uint8_t value = (uint8_t)(i * 3u);

        task_set_u8_ok(request_id++, "test.u8_rw", value);
        TEST_ASSERT_EQ_INT(value, control_test_u8_rw);
        task_get_u8(request_id++, "test.u8_rw", value);
    }
    /* 80 requests from 0xf0: the request_id passed 0xff and 0x00. */
    TEST_ASSERT_EQ_INT(0x40, request_id);
    task_get_u8(0xff, "test.u8_rw", 117u);
    task_get_u8(0x00, "test.u8_rw", 117u);
}

/* Error detail */

static void test_set_function_detail_is_sent_with_the_error(void) {
    control_test_use_table();
    control_test_error_code = CONTROLSERVICE_ERROR_BUSY;
    control_test_error_detail = "stop the stream first";
    expect_set_error_detail(0xa0, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 5 }, 1u,
                            CONTROLSERVICE_ERROR_BUSY, "stop the stream first");
}

static void test_get_function_detail_is_sent_with_the_error(void) {
    uint8_t request[32];

    control_test_use_table();
    control_test_error_code = CONTROLSERVICE_ERROR_INTERNAL_ERROR;
    control_test_error_detail = "sensor not answering";
    expect_error_detail(request, make_get(request, 0xa1, "test.error_fn"),
                        CONTROLSERVICE_ERROR_INTERNAL_ERROR,
                        "sensor not answering");
}

static void test_detail_is_ignored_on_success_and_cleared_per_request(void) {
    control_test_use_table();
    control_test_error_detail = "not an error";
    expect_set_ok(0xa2, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 7 }, 1u);
    TEST_ASSERT_EQ_INT(7, control_test_error_value);

    /* The detail of an earlier request is not sent with a later error. */
    control_test_error_detail = "first";
    control_test_error_code = CONTROLSERVICE_ERROR_BUSY;
    expect_set_error_detail(0xa3, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 7 }, 1u,
                            CONTROLSERVICE_ERROR_BUSY, "first");
    control_test_error_detail = NULL;
    expect_set_error(0xa4, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 7 }, 1u, CONTROLSERVICE_ERROR_BUSY);
}

static void test_detail_outside_a_request_is_ignored(void) {
    control_test_use_table();
    controlservice_error_detail("outside");
    control_test_error_code = CONTROLSERVICE_ERROR_BUSY;
    expect_set_error(0xa5, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 7 }, 1u, CONTROLSERVICE_ERROR_BUSY);
}

static void test_long_detail_is_cut_to_the_message_limit(void) {
    char long_detail[101];
    char expected[61];

    memset(long_detail, 'x', 100u);
    long_detail[100] = '\0';
    memset(expected, 'x', 60u);
    expected[60] = '\0';
    control_test_use_table();
    control_test_error_code = CONTROLSERVICE_ERROR_BUSY;
    control_test_error_detail = long_detail;
    expect_set_error_detail(0xa6, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 7 }, 1u,
                            CONTROLSERVICE_ERROR_BUSY, expected);
    /* The longest ERROR fits in the 64-byte message limit. */
    TEST_ASSERT_EQ_INT(64u, 4u + strlen(expected));
}

static void test_detail_is_never_cut_inside_a_utf8_character(void) {
    /* 59 ASCII bytes and a two-byte character: 61 bytes, one too many. The
     * character is left out whole. */
    char detail[64];
    char expected[64];

    memset(detail, 'a', 59u);
    memcpy(&detail[59], "\xc3\xa9", 3u);
    memcpy(expected, detail, 59u);
    expected[59] = '\0';
    control_test_use_table();
    control_test_error_code = CONTROLSERVICE_ERROR_BUSY;
    control_test_error_detail = detail;
    expect_set_error_detail(0xa7, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 7 }, 1u,
                            CONTROLSERVICE_ERROR_BUSY, expected);

    /* 58 ASCII bytes and the character: 60 bytes, it fits. */
    memset(detail, 'a', 58u);
    memcpy(&detail[58], "\xc3\xa9", 3u);
    expect_set_error_detail(0xa8, "test.error_fn", CONTROLSERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 7 }, 1u,
                            CONTROLSERVICE_ERROR_BUSY, detail);
}

static void test_detail_is_cut_to_the_response_capacity(void) {
    uint8_t request[32];
    uint8_t response[10];
    size_t response_len = 0u;
    const uint16_t request_len = make_set(request, 0xa9, "test.error_fn",
                                          CONTROLSERVICE_VALUE_TYPE_U8,
                                          (const uint8_t[]){ 7 }, 1u);

    control_test_use_table();
    control_test_error_code = CONTROLSERVICE_ERROR_BUSY;
    control_test_error_detail = "abcd\xc3\xa9" "fgh";
    TEST_ASSERT_TRUE(controlservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    /* 6 bytes of room: "abcd" and the whole two-byte character. */
    TEST_ASSERT_EQ_INT(10u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             CONTROLSERVICE_OP_ERROR, 0xa9,
                             CONTROLSERVICE_ERROR_BUSY, 6,
                             'a', 'b', 'c', 'd', 0xc3, 0xa9 }),
                         response, 10u);

    /* 5 bytes of room: the character does not fit and is left out. */
    TEST_ASSERT_TRUE(controlservice_handle_request_message(
        request, request_len, response, 9u, &response_len));
    TEST_ASSERT_EQ_INT(8u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             CONTROLSERVICE_OP_ERROR, 0xa9,
                             CONTROLSERVICE_ERROR_BUSY, 4,
                             'a', 'b', 'c', 'd' }),
                         response, 8u);
}

/* NOTIFY. These run after the task tests: the task is started and the
 * response handler is set. */

static void reset_notify_fake(void) {
    g_controlservice_task_fake.notify_busy = false;
    g_controlservice_task_fake.notify_calls = 0u;
    g_controlservice_task_fake.notify_taken = 0u;
    g_controlservice_task_fake.notify_len = 0u;
    g_controlservice_task_fake.order_len = 0u;
    g_controlservice_task_fake.notifications = 0u;
}

static void expect_notify_u8(const char *path, uint8_t value) {
    uint8_t expected[64];
    const size_t path_len = strlen(path);

    expected[0] = CONTROLSERVICE_OP_NOTIFY;
    expected[1] = (uint8_t)path_len;
    memcpy(&expected[2], path, path_len);
    expected[2 + path_len] = CONTROLSERVICE_VALUE_TYPE_U8;
    expected[3 + path_len] = 1u;
    expected[4 + path_len] = value;
    TEST_ASSERT_EQ_INT(5u + path_len, g_controlservice_task_fake.notify_len);
    TEST_ASSERT_BYTES_EQ(expected, g_controlservice_task_fake.notify,
                         5u + path_len);
}

static void test_notify_waits_for_a_notify_handler(void) {
    control_test_use_table();
    reset_notify_fake();
    controlservice_set_notify_handler(NULL);

    controlservice_notify("test.u8_rw");
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.notifications);
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.notify_calls);

    controlservice_set_notify_handler(controlservice_task_fake_notify_handler);
    controlservice_notify_handler_ready();
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_rw", 1u);
}

static void test_notify_sends_the_latest_value_once(void) {
    control_test_use_table();
    reset_notify_fake();

    control_test_u8_rw = 3u;
    controlservice_notify("test.u8_rw");
    control_test_u8_rw = 9u;
    controlservice_notify("test.u8_rw");
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_rw", 9u);

    /* Nothing is left pending. */
    controlservice_notify_handler_ready();
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.notify_calls);
}

static void test_notify_unknown_or_unreadable_path_is_ignored(void) {
    control_test_use_table();
    reset_notify_fake();

    controlservice_notify("test.missing");
    controlservice_notify("test.u8_w");
    controlservice_notify(NULL);
    TEST_ASSERT_EQ_INT(3u, controlservice_notify_get_ignored());
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.notifications);
}

static void test_notify_stays_pending_while_the_handler_is_busy(void) {
    control_test_use_table();
    reset_notify_fake();

    g_controlservice_task_fake.notify_busy = true;
    controlservice_notify("test.u8_rw");
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.notify_calls);
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.notify_taken);

    /* The value changes meanwhile: the latest one is sent. */
    control_test_u8_rw = 4u;
    g_controlservice_task_fake.notify_busy = false;
    controlservice_notify_handler_ready();
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_rw", 4u);
}

static void test_set_that_notifies_answers_before_the_notify(void) {
    uint8_t request[64];
    const uint8_t value = 5u;
    const uint8_t expected[] = { CONTROLSERVICE_OP_OK, 0xb0 };

    control_test_use_table();
    reset_notify_fake();
    task_expect(request,
                make_set(request, 0xb0, "test.u8_notify",
                         CONTROLSERVICE_VALUE_TYPE_U8, &value, 1u),
                expected, sizeof(expected));
    TEST_ASSERT_EQ_INT(2u, g_controlservice_task_fake.order_len);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"RN",
                         (const uint8_t *)g_controlservice_task_fake.order, 2u);
    /* The SET does not notify its own path, only the one it changed. */
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_r", 5u);
}

static void test_notify_with_a_failing_get_is_dropped(void) {
    control_test_use_table();
    reset_notify_fake();

    control_test_error_code = CONTROLSERVICE_ERROR_BUSY;
    controlservice_notify("test.error_fn");
    controlservice_notify("test.u8_rw");
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, controlservice_notify_get_dropped());
    TEST_ASSERT_EQ_INT(1u, g_controlservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_rw", 1u);
}

static void test_notify_too_large_for_a_message_is_dropped(void) {
    control_test_use_table();
    reset_notify_fake();

    control_test_string_len = 100u;
    controlservice_notify("test.string_fn");
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, controlservice_notify_get_dropped());
    TEST_ASSERT_EQ_INT(0u, g_controlservice_task_fake.notify_calls);
}

static void test_notify_sends_every_pending_path(void) {
    control_test_use_table();
    reset_notify_fake();

    controlservice_notify("test.u8_rw");
    controlservice_notify("test.bool_rw");
    controlservice_notify("test.u8_r");
    controlservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(3u, g_controlservice_task_fake.notify_taken);
}

static void test_notify_takes_paths_in_turn(void) {
    size_t first = 0u;
    size_t second = 0u;
    size_t third = 0u;

    control_test_use_table();
    reset_notify_fake();

    /* A path whose NOTIFY is put back, because the handler was busy, does
     * not keep another pending path waiting. */
    controlservice_notify("test.u8_rw");
    controlservice_notify("test.bool_rw");
    TEST_ASSERT_TRUE(controlservice_notify_take(&first));
    controlservice_notify_restore(first);
    TEST_ASSERT_TRUE(controlservice_notify_take(&second));
    TEST_ASSERT_TRUE(second != first);
    TEST_ASSERT_TRUE(controlservice_notify_take(&third));
    TEST_ASSERT_EQ_INT(first, third);
    TEST_ASSERT_TRUE(!controlservice_notify_take(&third));
}

int main(void) {
    /* Must run first: the registry has not been given a table yet. */
    test_no_table_answers_unknown_path();

    control_test_use_table();
    test_protocol_constants_match_wire_values();
    test_get_schema_modules_returns_empty_table_bytes_value();
    test_get_unknown_path_returns_unknown_path_error();
    test_get_upper_case_path_is_valid_path_syntax();
    test_set_path_returns_unknown_path_error_without_control_schema();
    test_unknown_it_operation_returns_unknown_operation_error();
    test_malformed_path_with_request_id_returns_malformed_error();
    test_too_short_message_has_no_response();

    test_registry_find_matches_the_whole_path();
    test_get_encodes_each_type();
    test_get_echoes_request_id();
    test_get_write_only_path_is_not_supported();
    test_get_malformed_path();
    test_get_trailing_bytes_after_path();
    test_get_string_that_fits_and_that_does_not_fit();
    test_error_response_fits_in_the_smallest_capacity();
    test_get_function_error_is_sent_unchanged();
    test_set_changes_the_variable_and_get_returns_it();
    test_set_read_only_path_is_not_supported();
    test_set_write_only_path();
    test_set_wrong_value_type();
    test_set_null_value_is_unsupported_not_malformed();
    test_set_range();
    test_set_u64_through_functions();
    test_set_function_error_is_sent_unchanged();
    test_set_malformed_value();
    test_set_unknown_path();
    test_cmd_returns_unknown_operation_error();
    test_set_function_detail_is_sent_with_the_error();
    test_get_function_detail_is_sent_with_the_error();
    test_detail_is_ignored_on_success_and_cleared_per_request();
    test_detail_outside_a_request_is_ignored();
    test_long_detail_is_cut_to_the_message_limit();
    test_detail_is_never_cut_inside_a_utf8_character();
    test_detail_is_cut_to_the_response_capacity();

    test_submit_before_start_is_refused();
    test_start_creates_the_control_task();
    test_submit_without_response_handler_is_refused();
    test_set_response_handler_receives_the_response();
    test_task_copies_the_request();
    test_task_refuses_a_second_request_until_the_first_is_handled();
    test_task_answers_every_request_once();
    test_task_notification_without_request_gives_no_response();
    test_task_request_buffer_size();
    test_task_response_capacity();
    test_task_request_sequence_and_request_id_wrap();
    test_notify_waits_for_a_notify_handler();
    test_notify_sends_the_latest_value_once();
    test_notify_unknown_or_unreadable_path_is_ignored();
    test_notify_stays_pending_while_the_handler_is_busy();
    test_set_that_notifies_answers_before_the_notify();
    test_notify_with_a_failing_get_is_dropped();
    test_notify_too_large_for_a_message_is_dropped();
    test_notify_sends_every_pending_path();
    test_notify_takes_paths_in_turn();

    /* An empty table again answers unknown_path. */
    controlservice_init_registry(NULL, 0u);
    test_no_table_answers_unknown_path();
    return 0;
}

#include "test_support.h"
#include "control_test_table.h"
#include "controlservice.h"
#include "controlservice_internal.h"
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

static void expect_error(const uint8_t *request, uint16_t request_len,
                         uint8_t error_code) {
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_ERROR, request[1], error_code, 0x00,
    };

    assert_control_response(request, request_len, expected, sizeof(expected));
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

static void expect_set_error(uint8_t request_id, const char *path, uint8_t type,
                             const uint8_t *data, uint8_t data_len,
                             uint8_t error_code) {
    uint8_t request[600];

    expect_error(request,
                 make_set(request, request_id, path, type, data, data_len),
                 error_code);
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
    expect_set_error(0x60, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_U16,
                     (const uint8_t[]){ 5, 0 }, 2u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    expect_set_error(0x61, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_I8,
                     (const uint8_t[]){ 5 }, 1u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    expect_set_error(0x62, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 1 }, 1u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    expect_set_error(0x63, "test.i32_rw", CONTROLSERVICE_VALUE_TYPE_U32,
                     (const uint8_t[]){ 5, 0, 0, 0 }, 4u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    expect_set_error(0x64, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_STRING,
                     (const uint8_t[]){ '5' }, 1u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    expect_set_error(0x65, "test.u64_fn", CONTROLSERVICE_VALUE_TYPE_I64,
                     (const uint8_t[]){ 1, 2, 3, 4, 5, 6, 7, 8 }, 8u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    TEST_ASSERT_EQ_INT(1, control_test_u8_rw);
    TEST_ASSERT_EQ_INT(0, control_test_i32_rw);
    TEST_ASSERT_TRUE(control_test_u64 == 0u);
}

static void test_set_null_value_is_unsupported_not_malformed(void) {
    control_test_use_table();
    expect_set_error(0x66, "test.u8_rw", CONTROLSERVICE_VALUE_TYPE_NULL, NULL, 0u,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    TEST_ASSERT_EQ_INT(1, control_test_u8_rw);
}

static void test_set_range(void) {
    control_test_use_table();

    /* test.u8_range: 10 to 100, starts at 50. */
    expect_set_error(0x70, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 9 }, 1u,
                     CONTROLSERVICE_ERROR_INVALID_VALUE);
    expect_set_error(0x71, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 101 }, 1u,
                     CONTROLSERVICE_ERROR_INVALID_VALUE);
    expect_set_error(0x72, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 255 }, 1u,
                     CONTROLSERVICE_ERROR_INVALID_VALUE);
    TEST_ASSERT_EQ_INT(50, control_test_u8_range);
    expect_set_ok(0x73, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 10 }, 1u);
    TEST_ASSERT_EQ_INT(10, control_test_u8_range);
    expect_set_ok(0x74, "test.u8_range", CONTROLSERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 100 }, 1u);
    TEST_ASSERT_EQ_INT(100, control_test_u8_range);

    /* test.i16_range: -500 to 500, starts at 0. -501 is 0xfe0b. */
    expect_set_error(0x75, "test.i16_range", CONTROLSERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 0x0b, 0xfe }, 2u,
                     CONTROLSERVICE_ERROR_INVALID_VALUE);
    expect_set_error(0x76, "test.i16_range", CONTROLSERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 0xf5, 0x01 }, 2u, /* 501 */
                     CONTROLSERVICE_ERROR_INVALID_VALUE);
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

    /* An empty table again answers unknown_path. */
    controlservice_init_registry(NULL, 0u);
    test_no_table_answers_unknown_path();
    return 0;
}

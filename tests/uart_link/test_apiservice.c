#include "test_support.h"
#include "app_config.h"
#include "apiservice_task_fake.h"
#include "apiservice_test_table.h"
#include "apiservice.h"
#include "apiservice_error.h"
#include "apiservice_notify.h"
#include "apiservice_registry.h"
#include "apiservice_value.h"

static void assert_apiservice_response(const uint8_t *request,
                                    uint16_t request_len,
                                    const uint8_t *expected,
                                    uint16_t expected_len) {
    uint8_t response[300];
    size_t response_len = 99u;

    TEST_ASSERT_TRUE(apiservice_handle_request_message(request,
                                                           request_len,
                                                           response,
                                                           sizeof(response),
                                                           &response_len));
    TEST_ASSERT_EQ_INT(expected_len, response_len);
    TEST_ASSERT_BYTES_EQ(expected, response, response_len);
}

static void test_protocol_constants_match_wire_values(void) {
    TEST_ASSERT_EQ_INT(0x01, APISERVICE_OP_GET);
    TEST_ASSERT_EQ_INT(0x02, APISERVICE_OP_SET);
    TEST_ASSERT_EQ_INT(0x03, APISERVICE_OP_CMD);
    TEST_ASSERT_EQ_INT(0x80, APISERVICE_OP_OK);
    TEST_ASSERT_EQ_INT(0x81, APISERVICE_OP_VALUE);
    TEST_ASSERT_EQ_INT(0x82, APISERVICE_OP_ERROR);
    TEST_ASSERT_EQ_INT(0x01, APISERVICE_ERROR_MALFORMED_MESSAGE);
    TEST_ASSERT_EQ_INT(0x02, APISERVICE_ERROR_UNKNOWN_OPERATION);
    TEST_ASSERT_EQ_INT(0x03, APISERVICE_ERROR_UNKNOWN_PATH);
    TEST_ASSERT_EQ_INT(0x04, APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    TEST_ASSERT_EQ_INT(0x05, APISERVICE_ERROR_INVALID_VALUE);
    TEST_ASSERT_EQ_INT(0x06, APISERVICE_ERROR_OPERATION_NOT_SUPPORTED);
    TEST_ASSERT_EQ_INT(0x08, APISERVICE_ERROR_BUSY);
    TEST_ASSERT_EQ_INT(0x09, APISERVICE_ERROR_INTERNAL_ERROR);
    TEST_ASSERT_EQ_INT(0x0a, APISERVICE_ERROR_ACCESS_DENIED);
    TEST_ASSERT_EQ_INT(0x01, APISERVICE_TRUSTED_WRITE);
    TEST_ASSERT_EQ_INT(0x21, APISERVICE_VALUE_TYPE_BYTES);
    TEST_ASSERT_EQ_INT(0u, APISERVICE_VERSION_MAJOR);
    TEST_ASSERT_EQ_INT(0u, APISERVICE_VERSION_MINOR);
    TEST_ASSERT_EQ_INT(1u, APISERVICE_RX_CREDIT);
}

static void test_get_schema_module_count_returns_u8_value(void) {
    const uint8_t request[] = {
        APISERVICE_OP_GET, 0x2a, 0x18,
        'm', 'e', 't', 'a', '.', 's', 'c', 'h', 'e', 'm', 'a',
        '_', 'm', 'o', 'd', 'u', 'l', 'e', '_', 'c', 'o', 'u', 'n', 't',
    };
    const uint8_t expected[] = {
        APISERVICE_OP_VALUE, 0x2a, APISERVICE_VALUE_TYPE_U8, 0x01,
        (uint8_t)apiservice_test_contract_table_count,
    };

    assert_apiservice_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_get_unknown_path_returns_unknown_path_error(void) {
    const uint8_t request[] = {
        APISERVICE_OP_GET, 0x11, 0x09, 'a', 'p', 'p', '.', 's', 't', 'a', 't', 'e',
    };
    const uint8_t expected[] = {
        APISERVICE_OP_ERROR, 0x11, APISERVICE_ERROR_UNKNOWN_PATH, 0x00,
    };

    assert_apiservice_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_get_upper_case_path_is_valid_path_syntax(void) {
    const uint8_t request[] = {
        APISERVICE_OP_GET, 0x14, 0x09, 'A', 'p', 'p', '.', 'S', 't', 'A', 'T', 'E',
    };
    const uint8_t expected[] = {
        APISERVICE_OP_ERROR, 0x14, APISERVICE_ERROR_UNKNOWN_PATH, 0x00,
    };

    assert_apiservice_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_set_path_returns_unknown_path_error_without_apiservice_schema(void) {
    const uint8_t request[] = {
        APISERVICE_OP_SET, 0x12, 0x09, 'a', 'p', 'p', '.', 's', 't', 'a', 't', 'e',
        0x01, 0x01, 0x01,
    };
    const uint8_t expected[] = {
        APISERVICE_OP_ERROR, 0x12, APISERVICE_ERROR_UNKNOWN_PATH, 0x00,
    };

    assert_apiservice_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_unknown_it_operation_returns_unknown_operation_error(void) {
    const uint8_t request[] = { 0x04, 0x44 };
    const uint8_t expected[] = {
        APISERVICE_OP_ERROR,
        0x44,
        APISERVICE_ERROR_UNKNOWN_OPERATION,
        0x00,
    };

    assert_apiservice_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_malformed_path_with_request_id_returns_malformed_error(void) {
    const uint8_t request[] = { APISERVICE_OP_GET, 0x55, 0x00 };
    const uint8_t expected[] = {
        APISERVICE_OP_ERROR,
        0x55,
        APISERVICE_ERROR_MALFORMED_MESSAGE,
        0x00,
    };

    assert_apiservice_response(request, sizeof(request), expected, sizeof(expected));
}

static void test_too_short_message_has_no_response(void) {
    const uint8_t request[] = { APISERVICE_OP_GET };
    uint8_t response[8];
    size_t response_len = 99u;

    TEST_ASSERT_TRUE(!apiservice_handle_request_message(request,
                                                            sizeof(request),
                                                            response,
                                                            sizeof(response),
                                                            &response_len));
    TEST_ASSERT_EQ_INT(0, response_len);
}

/* Request builders and response checks for the tests below. */

static uint16_t make_get(uint8_t *request, uint8_t request_id, const char *path) {
    const size_t path_len = strlen(path);

    request[0] = APISERVICE_OP_GET;
    request[1] = request_id;
    request[2] = (uint8_t)path_len;
    memcpy(&request[3], path, path_len);
    return (uint16_t)(3u + path_len);
}

static uint16_t make_set(uint8_t *request, uint8_t request_id, const char *path,
                         uint8_t type, const uint8_t *data, uint8_t data_len) {
    uint16_t len = make_get(request, request_id, path);

    request[0] = APISERVICE_OP_SET;
    request[len++] = type;
    request[len++] = data_len;
    if (data_len > 0u) {
        memcpy(&request[len], data, data_len);
    }
    return (uint16_t)(len + data_len);
}

static uint16_t make_cmd(uint8_t *request, uint8_t request_id, const char *path) {
    uint16_t len = make_get(request, request_id, path);

    request[0] = APISERVICE_OP_CMD;
    return len;
}

static uint16_t make_cmd_arg(uint8_t *request, uint8_t request_id,
                             const char *path, uint8_t type,
                             const uint8_t *data, uint8_t data_len) {
    uint16_t len = make_set(request, request_id, path, type, data, data_len);

    request[0] = APISERVICE_OP_CMD;
    return len;
}

static void expect_error_detail(const uint8_t *request, uint16_t request_len,
                                uint8_t error_code, const char *detail) {
    uint8_t expected[300];
    const size_t detail_len = strlen(detail);

    expected[0] = APISERVICE_OP_ERROR;
    expected[1] = request[1];
    expected[2] = error_code;
    expected[3] = (uint8_t)detail_len;
    memcpy(&expected[4], detail, detail_len);
    assert_apiservice_response(request, request_len, expected,
                            (uint16_t)(4u + detail_len));
}

static void expect_error(const uint8_t *request, uint16_t request_len,
                         uint8_t error_code) {
    expect_error_detail(request, request_len, error_code, "");
}

static void expect_ok(const uint8_t *request, uint16_t request_len) {
    const uint8_t expected[] = { APISERVICE_OP_OK, request[1] };

    assert_apiservice_response(request, request_len, expected, sizeof(expected));
}

static void expect_get_value(uint8_t request_id, const char *path, uint8_t type,
                             const uint8_t *data, uint8_t data_len) {
    uint8_t request[300];
    uint8_t expected[300];
    const uint16_t request_len = make_get(request, request_id, path);

    expected[0] = APISERVICE_OP_VALUE;
    expected[1] = request_id;
    expected[2] = type;
    expected[3] = data_len;
    if (data_len > 0u) {
        memcpy(&expected[4], data, data_len);
    }
    assert_apiservice_response(request, request_len, expected,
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
    uint8_t request[64];

    expect_get_error(0x01, "meta.schema_module_count",
                     APISERVICE_ERROR_UNKNOWN_PATH);
    expect_get_error(0x02, "test.u8_rw", APISERVICE_ERROR_UNKNOWN_PATH);
    expect_set_error(0x03, "test.u8_rw", APISERVICE_VALUE_TYPE_U8, &one, 1u,
                     APISERVICE_ERROR_UNKNOWN_PATH);
    expect_error(request, make_cmd(request, 0x04, "test.cmd_none"),
                 APISERVICE_ERROR_UNKNOWN_PATH);
    TEST_ASSERT_TRUE(apiservice_find_state_entry(
                         (const uint8_t *)"test.u8_rw", 10u) == NULL);
    TEST_ASSERT_TRUE(apiservice_find_cmd_entry(
                         (const uint8_t *)"test.cmd_none", 13u) == NULL);
}

static void test_registry_find_matches_the_whole_path(void) {
    const apiservice_state_entry_t *entry;
    const apiservice_cmd_entry_t *cmd;

    apiservice_test_use_table();
    entry = apiservice_find_state_entry((const uint8_t *)"test.u8_rw", 10u);
    TEST_ASSERT_TRUE(entry != NULL);
    TEST_ASSERT_TRUE(entry->ctx == &apiservice_test_u8_rw);
    /* A prefix of a path and a path with a known prefix are not the path. */
    TEST_ASSERT_TRUE(apiservice_find_state_entry(
                         (const uint8_t *)"test.u8_r", 9u)->ctx ==
                     &apiservice_test_u8_r);
    TEST_ASSERT_TRUE(apiservice_find_state_entry(
                         (const uint8_t *)"test.u8_", 8u) == NULL);
    TEST_ASSERT_TRUE(apiservice_find_state_entry(
                         (const uint8_t *)"test.u8_rwx", 11u) == NULL);
    TEST_ASSERT_TRUE(apiservice_find_state_entry(
                         (const uint8_t *)"Test.u8_rw", 10u) == NULL);

    cmd = apiservice_find_cmd_entry((const uint8_t *)"test.cmd_u16", 12u);
    TEST_ASSERT_TRUE(cmd != NULL);
    TEST_ASSERT_TRUE(cmd->cmd_fn == apiservice_test_cmd_u16);
    TEST_ASSERT_TRUE(apiservice_find_cmd_entry(
                         (const uint8_t *)"test.cmd_u16_u32", 16u)->cmd_fn ==
                     apiservice_test_cmd_u16_u32);
    TEST_ASSERT_TRUE(apiservice_find_cmd_entry(
                         (const uint8_t *)"test.cmd_u1", 11u) == NULL);
}

/* GET */

static void test_get_encodes_each_type(void) {
    apiservice_test_use_table();

    apiservice_test_u8_rw = 0xa5u;
    expect_get_value(0x20, "test.u8_rw", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 0xa5 }, 1u);

    apiservice_test_bool_rw = true;
    expect_get_value(0x21, "test.bool_rw", APISERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 0x01 }, 1u);
    apiservice_test_bool_rw = false;
    expect_get_value(0x22, "test.bool_rw", APISERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 0x00 }, 1u);

    apiservice_test_i32_rw = -2; /* 0xfffffffe */
    expect_get_value(0x23, "test.i32_rw", APISERVICE_VALUE_TYPE_I32,
                     (const uint8_t[]){ 0xfe, 0xff, 0xff, 0xff }, 4u);
    apiservice_test_i32_rw = 0x12345678;
    expect_get_value(0x24, "test.i32_rw", APISERVICE_VALUE_TYPE_I32,
                     (const uint8_t[]){ 0x78, 0x56, 0x34, 0x12 }, 4u);

    apiservice_test_i16_range = -500; /* 0xfe0c */
    expect_get_value(0x25, "test.i16_range", APISERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 0x0c, 0xfe }, 2u);

    apiservice_test_u8_range = 50u;
    expect_get_value(0x26, "test.u8_range", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 50 }, 1u);

    apiservice_test_u64 = 0x0102030405060708u;
    expect_get_value(0x27, "test.u64_fn", APISERVICE_VALUE_TYPE_U64,
                     (const uint8_t[]){ 0x08, 0x07, 0x06, 0x05,
                                        0x04, 0x03, 0x02, 0x01 }, 8u);

    apiservice_test_u8_r = 7u;
    expect_get_value(0x28, "test.u8_r", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 7 }, 1u);

    dbg_var = 9u;
    expect_get_value(0x29, "debug.dbg_var", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 9 }, 1u);
}

static void test_get_echoes_request_id(void) {
    apiservice_test_use_table();
    apiservice_test_u8_rw = 3u;
    expect_get_value(0x00, "test.u8_rw", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 3 }, 1u);
    expect_get_value(0xff, "test.u8_rw", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 3 }, 1u);
}

static void test_get_write_only_path_is_not_supported(void) {
    apiservice_test_use_table();
    expect_get_error(0x30, "test.u8_w",
                     APISERVICE_ERROR_OPERATION_NOT_SUPPORTED);
}

static void test_get_malformed_path(void) {
    apiservice_test_use_table();
    expect_get_error(0x31, "", APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x32, "test.u8-rw", APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x33, "test u8_rw", APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x34, "test.u8_rw.", APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x35, ".test.u8_rw", APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x36, "test..u8_rw", APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_error(0x37, "test._u8_rw", APISERVICE_ERROR_MALFORMED_MESSAGE);

    /* No path at all, and a path_len that runs past the end of the message. */
    const uint8_t no_path[] = { APISERVICE_OP_GET, 0x38 };
    expect_error(no_path, sizeof(no_path),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    const uint8_t truncated[] = { APISERVICE_OP_GET, 0x39, 0x0a, 't', 'e' };
    expect_error(truncated, sizeof(truncated),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    /* An embedded NUL byte. */
    const uint8_t with_nul[] = { APISERVICE_OP_GET, 0x3a, 0x03, 'a', 0, 'b' };
    expect_error(with_nul, sizeof(with_nul),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
}

static void test_get_trailing_bytes_after_path(void) {
    uint8_t request[32];
    uint16_t request_len;

    apiservice_test_use_table();
    request_len = make_get(request, 0x3b, "test.u8_rw");
    request[request_len++] = 0x00;
    expect_error(request, request_len, APISERVICE_ERROR_MALFORMED_MESSAGE);
}

static void test_get_string_that_fits_and_that_does_not_fit(void) {
    uint8_t request[32];
    uint8_t response[64];
    size_t response_len = 0u;
    const uint16_t request_len = make_get(request, 0x40, "test.string_fn");

    apiservice_test_use_table();

    /* A VALUE response is 4 bytes plus the value: 60 bytes fill a capacity
     * of 64 exactly. */
    apiservice_test_string_len = 60u;
    TEST_ASSERT_TRUE(apiservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(64u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             APISERVICE_OP_VALUE, 0x40,
                             APISERVICE_VALUE_TYPE_STRING, 60u, 'a', 'a' }),
                         response, 6u);
    TEST_ASSERT_EQ_INT('a', response[63]);

    /* One byte more does not fit. */
    apiservice_test_string_len = 61u;
    TEST_ASSERT_TRUE(apiservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(4u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             APISERVICE_OP_ERROR, 0x40,
                             APISERVICE_ERROR_INTERNAL_ERROR, 0x00 }),
                         response, 4u);

    /* An empty string, and the longest value a TLV can hold. */
    apiservice_test_string_len = 0u;
    expect_get_value(0x41, "test.string_fn", APISERVICE_VALUE_TYPE_STRING,
                     NULL, 0u);
    apiservice_test_string_len = 255u;
    uint8_t longest[255];
    memset(longest, 'a', sizeof(longest));
    expect_get_value(0x42, "test.string_fn", APISERVICE_VALUE_TYPE_STRING,
                     longest, sizeof(longest));
}

static void test_error_response_fits_in_the_smallest_capacity(void) {
    uint8_t request[32];
    uint8_t response[4];
    size_t response_len = 0u;
    const uint16_t request_len = make_get(request, 0x43, "test.u8_rw");

    apiservice_test_use_table();
    /* VALUE u8 is 5 bytes, so 4 bytes of capacity gives internal_error. */
    TEST_ASSERT_TRUE(apiservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(4u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             APISERVICE_OP_ERROR, 0x43,
                             APISERVICE_ERROR_INTERNAL_ERROR, 0x00 }),
                         response, 4u);
}

static void test_get_function_error_is_sent_unchanged(void) {
    apiservice_test_use_table();

    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    expect_get_error(0x44, "test.error_fn", APISERVICE_ERROR_BUSY);
    apiservice_test_error_code = APISERVICE_ERROR_INTERNAL_ERROR;
    expect_get_error(0x45, "test.error_fn", APISERVICE_ERROR_INTERNAL_ERROR);
    TEST_ASSERT_EQ_INT(2u, apiservice_test_error_get_calls);

    apiservice_test_error_code = 0u;
    apiservice_test_error_value = 0x5au;
    expect_get_value(0x46, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 0x5a }, 1u);
}

/* SET */

static void test_set_changes_the_variable_and_get_returns_it(void) {
    apiservice_test_use_table();

    expect_set_ok(0x50, "test.u8_rw", APISERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 42 }, 1u);
    TEST_ASSERT_EQ_INT(42, apiservice_test_u8_rw);
    expect_get_value(0x51, "test.u8_rw", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 42 }, 1u);

    expect_set_ok(0x52, "test.bool_rw", APISERVICE_VALUE_TYPE_BOOL,
                  (const uint8_t[]){ 0x01 }, 1u);
    TEST_ASSERT_TRUE(apiservice_test_bool_rw);
    expect_get_value(0x53, "test.bool_rw", APISERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 0x01 }, 1u);

    expect_set_ok(0x54, "test.i32_rw", APISERVICE_VALUE_TYPE_I32,
                  (const uint8_t[]){ 0x00, 0x00, 0x00, 0x80 }, 4u);
    TEST_ASSERT_TRUE(apiservice_test_i32_rw == INT32_MIN);
    expect_get_value(0x55, "test.i32_rw", APISERVICE_VALUE_TYPE_I32,
                     (const uint8_t[]){ 0x00, 0x00, 0x00, 0x80 }, 4u);

    expect_set_ok(0x56, "debug.dbg_var", APISERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 200 }, 1u);
    TEST_ASSERT_EQ_INT(200, dbg_var);
}

static void test_set_read_only_path_is_not_supported(void) {
    apiservice_test_use_table();
    expect_set_error(0x57, "test.u8_r", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 99 }, 1u,
                     APISERVICE_ERROR_OPERATION_NOT_SUPPORTED);
    TEST_ASSERT_EQ_INT(7, apiservice_test_u8_r);
    /* Not supported is reported before the value type is looked at. */
    expect_set_error(0x58, "test.u8_r", APISERVICE_VALUE_TYPE_U16,
                     (const uint8_t[]){ 99, 0 }, 2u,
                     APISERVICE_ERROR_OPERATION_NOT_SUPPORTED);
    expect_set_error(0x59, "meta.schema_module_count", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 0 }, 1u,
                     APISERVICE_ERROR_OPERATION_NOT_SUPPORTED);
}

static void test_set_write_only_path(void) {
    apiservice_test_use_table();
    expect_set_ok(0x5a, "test.u8_w", APISERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 77 }, 1u);
    TEST_ASSERT_EQ_INT(77, apiservice_test_u8_w);
}

static void test_set_wrong_value_type(void) {
    apiservice_test_use_table();
    /* No implicit widening or narrowing, and no change of signedness. */
    expect_set_error_detail(0x60, "test.u8_rw", APISERVICE_VALUE_TYPE_U16,
                     (const uint8_t[]){ 5, 0 }, 2u,
                     APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got u16");
    expect_set_error_detail(0x61, "test.u8_rw", APISERVICE_VALUE_TYPE_I8,
                     (const uint8_t[]){ 5 }, 1u,
                     APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got i8");
    expect_set_error_detail(0x62, "test.u8_rw", APISERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 1 }, 1u,
                     APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got bool");
    expect_set_error_detail(0x63, "test.i32_rw", APISERVICE_VALUE_TYPE_U32,
                     (const uint8_t[]){ 5, 0, 0, 0 }, 4u,
                     APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected i32, got u32");
    expect_set_error_detail(0x64, "test.u8_rw", APISERVICE_VALUE_TYPE_STRING,
                     (const uint8_t[]){ '5' }, 1u,
                     APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got string");
    expect_set_error_detail(0x65, "test.u64_fn", APISERVICE_VALUE_TYPE_I64,
                     (const uint8_t[]){ 1, 2, 3, 4, 5, 6, 7, 8 }, 8u,
                     APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u64, got i64");
    TEST_ASSERT_EQ_INT(1, apiservice_test_u8_rw);
    TEST_ASSERT_EQ_INT(0, apiservice_test_i32_rw);
    TEST_ASSERT_TRUE(apiservice_test_u64 == 0u);
}

static void test_set_null_value_is_unsupported_not_malformed(void) {
    apiservice_test_use_table();
    expect_set_error_detail(0x66, "test.u8_rw", APISERVICE_VALUE_TYPE_NULL, NULL, 0u,
                     APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected u8, got null");
    TEST_ASSERT_EQ_INT(1, apiservice_test_u8_rw);
}

static void test_set_range(void) {
    apiservice_test_use_table();

    /* test.u8_range: 10 to 100, starts at 50. */
    expect_set_error_detail(0x70, "test.u8_range", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 9 }, 1u,
                     APISERVICE_ERROR_INVALID_VALUE,
                            "below min 10");
    expect_set_error_detail(0x71, "test.u8_range", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 101 }, 1u,
                     APISERVICE_ERROR_INVALID_VALUE,
                            "above max 100");
    expect_set_error_detail(0x72, "test.u8_range", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 255 }, 1u,
                     APISERVICE_ERROR_INVALID_VALUE,
                            "above max 100");
    TEST_ASSERT_EQ_INT(50, apiservice_test_u8_range);
    expect_set_ok(0x73, "test.u8_range", APISERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 10 }, 1u);
    TEST_ASSERT_EQ_INT(10, apiservice_test_u8_range);
    expect_set_ok(0x74, "test.u8_range", APISERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 100 }, 1u);
    TEST_ASSERT_EQ_INT(100, apiservice_test_u8_range);

    /* test.i16_range: -500 to 500, starts at 0. -501 is 0xfe0b. */
    expect_set_error_detail(0x75, "test.i16_range", APISERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 0x0b, 0xfe }, 2u,
                     APISERVICE_ERROR_INVALID_VALUE,
                            "below min -500");
    expect_set_error_detail(0x76, "test.i16_range", APISERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 0xf5, 0x01 }, 2u, /* 501 */
                     APISERVICE_ERROR_INVALID_VALUE,
                            "above max 500");
    TEST_ASSERT_EQ_INT(0, apiservice_test_i16_range);
    expect_set_ok(0x77, "test.i16_range", APISERVICE_VALUE_TYPE_I16,
                  (const uint8_t[]){ 0x0c, 0xfe }, 2u); /* -500 */
    TEST_ASSERT_EQ_INT(-500, apiservice_test_i16_range);
    expect_set_ok(0x78, "test.i16_range", APISERVICE_VALUE_TYPE_I16,
                  (const uint8_t[]){ 0xf4, 0x01 }, 2u); /* 500 */
    TEST_ASSERT_EQ_INT(500, apiservice_test_i16_range);
}

static void test_set_u64_through_functions(void) {
    apiservice_test_use_table();
    expect_set_ok(0x79, "test.u64_fn", APISERVICE_VALUE_TYPE_U64,
                  (const uint8_t[]){ 0xef, 0xcd, 0xab, 0x89,
                                     0x67, 0x45, 0x23, 0x01 }, 8u);
    TEST_ASSERT_TRUE(apiservice_test_u64 == 0x0123456789abcdefu);
    expect_get_value(0x7a, "test.u64_fn", APISERVICE_VALUE_TYPE_U64,
                     (const uint8_t[]){ 0xef, 0xcd, 0xab, 0x89,
                                        0x67, 0x45, 0x23, 0x01 }, 8u);
}

static void test_set_function_error_is_sent_unchanged(void) {
    static const uint8_t codes[] = {
        APISERVICE_ERROR_INVALID_VALUE,
        APISERVICE_ERROR_BUSY,
        APISERVICE_ERROR_INTERNAL_ERROR,
    };

    apiservice_test_use_table();
    for (size_t i = 0u; i < sizeof(codes); i++) {
        apiservice_test_error_code = codes[i];
        expect_set_error((uint8_t)(0x80u + i), "test.error_fn",
                         APISERVICE_VALUE_TYPE_U8, (const uint8_t[]){ 5 }, 1u,
                         codes[i]);
    }
    TEST_ASSERT_EQ_INT(3u, apiservice_test_error_set_calls);
    TEST_ASSERT_EQ_INT(0, apiservice_test_error_value);

    apiservice_test_error_code = 0u;
    expect_set_ok(0x83, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 5 }, 1u);
    TEST_ASSERT_EQ_INT(5, apiservice_test_error_value);
}

static void test_set_malformed_value(void) {
    uint8_t request[64];
    uint16_t request_len;

    apiservice_test_use_table();

    /* Fixed-size types with the wrong len. */
    expect_set_error(0x90, "test.u8_rw", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 1, 2 }, 2u,
                     APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x91, "test.u8_rw", APISERVICE_VALUE_TYPE_U8, NULL, 0u,
                     APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x92, "test.i32_rw", APISERVICE_VALUE_TYPE_I32,
                     (const uint8_t[]){ 1, 2, 3 }, 3u,
                     APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x93, "test.i16_range", APISERVICE_VALUE_TYPE_I16,
                     (const uint8_t[]){ 1 }, 1u,
                     APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x94, "test.u64_fn", APISERVICE_VALUE_TYPE_U64,
                     (const uint8_t[]){ 1, 2, 3, 4 }, 4u,
                     APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_set_error(0x95, "test.u8_rw", APISERVICE_VALUE_TYPE_NULL,
                     (const uint8_t[]){ 0 }, 1u,
                     APISERVICE_ERROR_MALFORMED_MESSAGE);

    /* A bool other than 0 and 1. */
    expect_set_error(0x96, "test.bool_rw", APISERVICE_VALUE_TYPE_BOOL,
                     (const uint8_t[]){ 2 }, 1u,
                     APISERVICE_ERROR_MALFORMED_MESSAGE);
    TEST_ASSERT_TRUE(!apiservice_test_bool_rw);

    /* A string with an embedded NUL byte. */
    expect_set_error(0x97, "test.string_fn", APISERVICE_VALUE_TYPE_STRING,
                     (const uint8_t[]){ 'a', 0, 'b' }, 3u,
                     APISERVICE_ERROR_MALFORMED_MESSAGE);

    /* A len that runs past the end of the message. */
    request_len = make_set(request, 0x98, "test.u8_rw",
                           APISERVICE_VALUE_TYPE_U8, (const uint8_t[]){ 1 }, 1u);
    request[request_len - 2u] = 2u;
    expect_error(request, request_len, APISERVICE_ERROR_MALFORMED_MESSAGE);

    /* Missing value, and a value with only its type byte. */
    request_len = make_get(request, 0x99, "test.u8_rw");
    request[0] = APISERVICE_OP_SET;
    expect_error(request, request_len, APISERVICE_ERROR_MALFORMED_MESSAGE);
    request[request_len++] = APISERVICE_VALUE_TYPE_U8;
    expect_error(request, request_len, APISERVICE_ERROR_MALFORMED_MESSAGE);

    /* Trailing bytes after the value. */
    request_len = make_set(request, 0x9a, "test.u8_rw",
                           APISERVICE_VALUE_TYPE_U8, (const uint8_t[]){ 1 }, 1u);
    request[request_len++] = 0x00;
    expect_error(request, request_len, APISERVICE_ERROR_MALFORMED_MESSAGE);

    /* A malformed message is reported before the path is looked up. */
    expect_set_error(0x9b, "no.such_path", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 1, 2 }, 2u,
                     APISERVICE_ERROR_MALFORMED_MESSAGE);

    TEST_ASSERT_EQ_INT(1, apiservice_test_u8_rw);
}

static void test_set_unknown_path(void) {
    apiservice_test_use_table();
    expect_set_error(0x9c, "no.such_path", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 1 }, 1u,
                     APISERVICE_ERROR_UNKNOWN_PATH);
    expect_get_error(0x9d, "no.such_path", APISERVICE_ERROR_UNKNOWN_PATH);
}

/* Other operations */

static void test_cmd_without_argument_answers_ok(void) {
    uint8_t request[64];

    apiservice_test_use_table();
    expect_ok(request, make_cmd(request, 0x13, "test.cmd_none"));
    TEST_ASSERT_EQ_INT(1u, apiservice_test_cmd_calls);
    TEST_ASSERT_TRUE(apiservice_test_cmd_arg_null);
    TEST_ASSERT_TRUE(apiservice_test_cmd_out_null);
}

static void test_cmd_with_argument_answers_ok(void) {
    uint8_t request[64];
    const uint8_t arg[] = { 0x34, 0x12 };

    apiservice_test_use_table();
    expect_ok(request,
              make_cmd_arg(request, 0x14, "test.cmd_u16",
                           APISERVICE_VALUE_TYPE_U16, arg, sizeof(arg)));
    TEST_ASSERT_EQ_INT(1u, apiservice_test_cmd_calls);
    TEST_ASSERT_TRUE(!apiservice_test_cmd_arg_null);
    TEST_ASSERT_TRUE(apiservice_test_cmd_out_null);
    TEST_ASSERT_EQ_INT(0x1234, apiservice_test_cmd_value);
}

static void test_cmd_with_result_answers_value(void) {
    uint8_t request[64];
    const uint8_t expected[] = {
        APISERVICE_OP_VALUE, 0x15, APISERVICE_VALUE_TYPE_U32, 0x04,
        0x78, 0x56, 0x34, 0x12,
    };

    apiservice_test_use_table();
    apiservice_test_cmd_value = 0x12345678u;
    assert_apiservice_response(request,
                               make_cmd(request, 0x15, "test.cmd_u32"),
                               expected, sizeof(expected));
    TEST_ASSERT_EQ_INT(1u, apiservice_test_cmd_calls);
    TEST_ASSERT_TRUE(apiservice_test_cmd_arg_null);
    TEST_ASSERT_TRUE(!apiservice_test_cmd_out_null);
    /* out->type is set before the command function is called. */
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_U32, apiservice_test_cmd_out_type);
}

static void test_cmd_with_argument_and_result(void) {
    uint8_t request[64];
    const uint8_t arg[] = { 0x15, 0x00 };
    const uint8_t expected[] = {
        APISERVICE_OP_VALUE, 0x16, APISERVICE_VALUE_TYPE_U32, 0x04,
        42, 0, 0, 0,
    };

    apiservice_test_use_table();
    assert_apiservice_response(request,
                               make_cmd_arg(request, 0x16, "test.cmd_u16_u32",
                                            APISERVICE_VALUE_TYPE_U16,
                                            arg, sizeof(arg)),
                               expected, sizeof(expected));
    TEST_ASSERT_TRUE(!apiservice_test_cmd_arg_null);
    TEST_ASSERT_TRUE(!apiservice_test_cmd_out_null);
}

static void test_cmd_bytes_argument_and_result(void) {
    uint8_t request[64];
    const uint8_t arg[] = { 0x00, 0xff, 0x7f };
    const uint8_t expected[] = {
        APISERVICE_OP_VALUE, 0x17, APISERVICE_VALUE_TYPE_BYTES, 0x03,
        0x00, 0xff, 0x7f,
    };
    const uint8_t expected_empty[] = {
        APISERVICE_OP_VALUE, 0x18, APISERVICE_VALUE_TYPE_BYTES, 0x00,
    };

    apiservice_test_use_table();
    assert_apiservice_response(request,
                               make_cmd_arg(request, 0x17, "test.cmd_echo",
                                            APISERVICE_VALUE_TYPE_BYTES,
                                            arg, sizeof(arg)),
                               expected, sizeof(expected));
    /* An empty argument is an argument, not a missing one. */
    assert_apiservice_response(request,
                               make_cmd_arg(request, 0x18, "test.cmd_echo",
                                            APISERVICE_VALUE_TYPE_BYTES,
                                            NULL, 0u),
                               expected_empty, sizeof(expected_empty));
}

/* States and commands are separate namespaces. */
static void test_cmd_and_state_namespaces(void) {
    uint8_t request[64];
    const uint8_t one = 1u;

    apiservice_test_use_table();
    expect_error(request, make_cmd(request, 0x20, "no.such_path"),
                 APISERVICE_ERROR_UNKNOWN_PATH);
    /* CMD on a state. */
    expect_error(request, make_cmd(request, 0x21, "test.u8_rw"),
                 APISERVICE_ERROR_UNKNOWN_PATH);
    expect_error(request,
                 make_cmd_arg(request, 0x22, "test.u8_rw",
                              APISERVICE_VALUE_TYPE_U8, &one, 1u),
                 APISERVICE_ERROR_UNKNOWN_PATH);
    /* GET and SET on a command. */
    expect_get_error(0x23, "test.cmd_none", APISERVICE_ERROR_UNKNOWN_PATH);
    expect_set_error(0x24, "test.cmd_u16", APISERVICE_VALUE_TYPE_U16,
                     (const uint8_t[]){ 1, 0 }, 2u,
                     APISERVICE_ERROR_UNKNOWN_PATH);
    TEST_ASSERT_EQ_INT(0u, apiservice_test_cmd_calls);
    TEST_ASSERT_EQ_INT(1, apiservice_test_u8_rw);
}

/* test.u8_r is a read-only state and a command. */
static void test_path_that_is_a_state_and_a_command(void) {
    uint8_t request[64];
    const uint8_t expected[] = {
        APISERVICE_OP_VALUE, 0x26, APISERVICE_VALUE_TYPE_U8, 0x01, 8,
    };

    apiservice_test_use_table();
    expect_get_value(0x25, "test.u8_r", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 7 }, 1u);
    assert_apiservice_response(request, make_cmd(request, 0x26, "test.u8_r"),
                               expected, sizeof(expected));
    expect_get_value(0x27, "test.u8_r", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 8 }, 1u);
    /* SET uses the state, which is read-only. */
    expect_set_error(0x28, "test.u8_r", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 1 }, 1u,
                     APISERVICE_ERROR_OPERATION_NOT_SUPPORTED);
    TEST_ASSERT_EQ_INT(1u, apiservice_test_cmd_calls);
}

static void test_cmd_argument_type_mismatch(void) {
    uint8_t request[64];
    const uint8_t one = 1u;

    apiservice_test_use_table();
    /* An argument to a command without one. */
    expect_error_detail(request,
                        make_cmd_arg(request, 0x30, "test.cmd_none",
                                     APISERVICE_VALUE_TYPE_U8, &one, 1u),
                        APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                        "expected none, got u8");
    /* No argument to a command with one. */
    expect_error_detail(request, make_cmd(request, 0x31, "test.cmd_u16"),
                        APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                        "expected u16, got none");
    /* No implicit widening. */
    expect_error_detail(request,
                        make_cmd_arg(request, 0x32, "test.cmd_u16",
                                     APISERVICE_VALUE_TYPE_U8, &one, 1u),
                        APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                        "expected u16, got u8");
    /* A NULL argument is decoded, so it is unsupported, not malformed. */
    expect_error_detail(request,
                        make_cmd_arg(request, 0x33, "test.cmd_u16",
                                     APISERVICE_VALUE_TYPE_NULL, NULL, 0u),
                        APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                        "expected u16, got null");
    expect_error_detail(request,
                        make_cmd_arg(request, 0x34, "test.cmd_u32",
                                     APISERVICE_VALUE_TYPE_NULL, NULL, 0u),
                        APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                        "expected none, got null");
    TEST_ASSERT_EQ_INT(0u, apiservice_test_cmd_calls);
}

static void test_cmd_malformed(void) {
    const uint8_t header_only[] = { APISERVICE_OP_CMD, 0x40 };
    const uint8_t empty_path[] = { APISERVICE_OP_CMD, 0x41, 0x00 };
    const uint8_t truncated_path[] = { APISERVICE_OP_CMD, 0x42, 0x09, 'a' };
    const uint8_t bad_path[] = {
        APISERVICE_OP_CMD, 0x43, 0x05, 't', 'e', 's', 't', '.',
    };
    /* A type code without a length. */
    const uint8_t truncated_value[] = {
        APISERVICE_OP_CMD, 0x44, 0x0c,
        't', 'e', 's', 't', '.', 'c', 'm', 'd', '_', 'u', '1', '6',
        APISERVICE_VALUE_TYPE_U16,
    };
    /* A u16 with a length of 1. */
    const uint8_t wrong_length[] = {
        APISERVICE_OP_CMD, 0x45, 0x0c,
        't', 'e', 's', 't', '.', 'c', 'm', 'd', '_', 'u', '1', '6',
        APISERVICE_VALUE_TYPE_U16, 0x01, 0x05,
    };
    const uint8_t unknown_type[] = {
        APISERVICE_OP_CMD, 0x46, 0x0c,
        't', 'e', 's', 't', '.', 'c', 'm', 'd', '_', 'u', '1', '6',
        0xff, 0x00,
    };
    const uint8_t trailing_bytes[] = {
        APISERVICE_OP_CMD, 0x47, 0x0c,
        't', 'e', 's', 't', '.', 'c', 'm', 'd', '_', 'u', '1', '6',
        APISERVICE_VALUE_TYPE_U16, 0x02, 0x05, 0x00, 0x00,
    };

    apiservice_test_use_table();
    expect_error(header_only, sizeof(header_only),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_error(empty_path, sizeof(empty_path),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_error(truncated_path, sizeof(truncated_path),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_error(bad_path, sizeof(bad_path),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_error(truncated_value, sizeof(truncated_value),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_error(wrong_length, sizeof(wrong_length),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_error(unknown_type, sizeof(unknown_type),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_error(trailing_bytes, sizeof(trailing_bytes),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    TEST_ASSERT_EQ_INT(0u, apiservice_test_cmd_calls);
}

static void test_cmd_function_error_is_sent_unchanged(void) {
    uint8_t request[64];

    apiservice_test_use_table();
    apiservice_test_error_code = APISERVICE_ERROR_COMMAND_REJECTED;
    apiservice_test_error_detail = "stop the stream first";
    expect_error_detail(request, make_cmd(request, 0x50, "test.cmd_none"),
                        APISERVICE_ERROR_COMMAND_REJECTED,
                        "stop the stream first");
    /* A command with a result answers ERROR, not VALUE. */
    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    apiservice_test_error_detail = NULL;
    expect_error(request, make_cmd(request, 0x51, "test.cmd_u32"),
                 APISERVICE_ERROR_BUSY);
    TEST_ASSERT_EQ_INT(2u, apiservice_test_cmd_calls);

    /* A detail set by a command that succeeds is not sent. */
    apiservice_test_error_code = 0u;
    apiservice_test_error_detail = "ignored";
    expect_ok(request, make_cmd(request, 0x52, "test.cmd_none"));
    apiservice_test_error_detail = NULL;
}

static void test_cmd_result_that_does_not_fit(void) {
    uint8_t request[64];
    uint8_t response[64];
    size_t response_len = 0u;
    const uint16_t request_len = make_cmd(request, 0x60, "test.cmd_string");

    apiservice_test_use_table();
    /* VALUE is the header and the TLV: 4 bytes plus the string. */
    apiservice_test_string_len = 60u;
    TEST_ASSERT_TRUE(apiservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(64u, response_len);
    TEST_ASSERT_EQ_INT(APISERVICE_OP_VALUE, response[0]);

    apiservice_test_string_len = 61u;
    TEST_ASSERT_TRUE(apiservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(4u, response_len);
    TEST_ASSERT_EQ_INT(APISERVICE_OP_ERROR, response[0]);
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INTERNAL_ERROR, response[2]);
    /* The command has run. */
    TEST_ASSERT_EQ_INT(2u, apiservice_test_cmd_calls);
}

/* A state and a command of type null. They have their own table, since no
 * other test needs them. */

static unsigned int s_null_set_calls;
static unsigned int s_null_cmd_calls;
static bool s_null_cmd_arg_is_null_type;
static uint8_t s_null_cmd_out_type;

static uint8_t null_get(const void *ctx, apiservice_value_t *out) {
    (void)ctx;
    (void)out;
    return 0u;
}

static uint8_t null_set(void *ctx, const apiservice_value_t *in) {
    (void)ctx;
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_NULL, in->type);
    s_null_set_calls++;
    return 0u;
}

static uint8_t null_cmd(const apiservice_value_t *arg,
                        apiservice_value_t *out) {
    s_null_cmd_calls++;
    s_null_cmd_arg_is_null_type =
        arg != NULL && arg->type == APISERVICE_VALUE_TYPE_NULL;
    s_null_cmd_out_type = out == NULL ? APISERVICE_CMD_NONE : out->type;
    return 0u;
}

static const apiservice_state_entry_t s_null_state_table[] = {
    { .path = "test.null", .path_len = 9u,
      .type = APISERVICE_VALUE_TYPE_NULL,
      .get_fn = null_get, .set_fn = null_set, .ctx = NULL },
};

static const apiservice_cmd_entry_t s_null_cmd_table[] = {
    { .path = "test.cmd_null", .path_len = 13u,
      .arg_type = APISERVICE_VALUE_TYPE_NULL,
      .result_type = APISERVICE_VALUE_TYPE_NULL,
      .cmd_fn = null_cmd },
};

static void use_null_table(void) {
    apiservice_test_reset();
    apiservice_init_registry(s_null_state_table, 1u, s_null_cmd_table, 1u,
                             NULL, 0u);
    apiservice_notify_reset();
    s_null_set_calls = 0u;
    s_null_cmd_calls = 0u;
    s_null_cmd_arg_is_null_type = false;
    s_null_cmd_out_type = 0u;
}

static void test_encode_null_value(void) {
    const apiservice_value_t value = { .type = APISERVICE_VALUE_TYPE_NULL };
    uint8_t buf[3] = { 0xaa, 0xaa, 0xaa };
    size_t len = 0u;

    TEST_ASSERT_TRUE(apiservice_encode_value(&value, buf, 2u, &len));
    TEST_ASSERT_EQ_INT(2u, len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){ 0x00, 0x00, 0xaa }), buf, 3u);

    /* The type and length bytes need room, also without data. */
    TEST_ASSERT_TRUE(!apiservice_encode_value(&value, buf, 1u, &len));
}

static void test_null_state_get_and_set(void) {
    use_null_table();
    expect_get_value(0x70, "test.null", APISERVICE_VALUE_TYPE_NULL, NULL, 0u);
    expect_set_ok(0x71, "test.null", APISERVICE_VALUE_TYPE_NULL, NULL, 0u);
    TEST_ASSERT_EQ_INT(1u, s_null_set_calls);

    expect_set_error_detail(0x72, "test.null", APISERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 1 }, 1u,
                            APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                            "expected null, got u8");
    TEST_ASSERT_EQ_INT(1u, s_null_set_calls);
}

static void test_null_cmd_argument_and_result(void) {
    uint8_t request[64];
    const uint8_t expected[] = {
        APISERVICE_OP_VALUE, 0x73, APISERVICE_VALUE_TYPE_NULL, 0x00,
    };

    use_null_table();
    assert_apiservice_response(request,
                               make_cmd_arg(request, 0x73, "test.cmd_null",
                                            APISERVICE_VALUE_TYPE_NULL,
                                            NULL, 0u),
                               expected, sizeof(expected));
    TEST_ASSERT_EQ_INT(1u, s_null_cmd_calls);
    TEST_ASSERT_TRUE(s_null_cmd_arg_is_null_type);
    TEST_ASSERT_EQ_INT(APISERVICE_VALUE_TYPE_NULL, s_null_cmd_out_type);

    /* A null argument is an argument, so leaving it out is a mismatch. */
    expect_error_detail(request, make_cmd(request, 0x74, "test.cmd_null"),
                        APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                        "expected null, got none");
    TEST_ASSERT_EQ_INT(1u, s_null_cmd_calls);
}

/* The API Service task. Requests go through apiservice_submit_request() and
 * the task, and the response through the response handler of the task fake.
 * Each test runs the task until it blocks, so the API Service is idle for
 * the next test. */

/* The capacity that the runtime passes: the payload that the Crazyflie
 * negotiates. */
#define TASK_TEST_CAPACITY 64u

static void test_submit_before_init_is_refused(void) {
    const uint8_t request[] = { APISERVICE_OP_GET, 0x01, 0x01, 'a' };

    TEST_ASSERT_TRUE(!apiservice_submit_request(request, sizeof(request),
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.notifications);
}

static void test_init_creates_the_apiservice_task(void) {
    TEST_ASSERT_EQ_INT(0, apiservice_init());
    /* apiservice_init() gives the registry the tables of the linker script. */
    apiservice_test_use_table();
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.tasks_created);
    TEST_ASSERT_EQ_INT(TASK_PRIORITY_APISERVICE, g_apiservice_task_fake.priority);
    /* The task waits for the first request. */
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.response_calls);
}

static void test_submit_without_response_handler_is_refused(void) {
    const uint8_t request[] = { APISERVICE_OP_GET, 0x01, 0x01, 'a' };

    TEST_ASSERT_TRUE(!apiservice_submit_request(request, sizeof(request),
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.notifications);

    /* Removing the handler refuses requests again. */
    apiservice_set_response_handler(apiservice_task_fake_response_handler);
    apiservice_set_response_handler(NULL);
    TEST_ASSERT_TRUE(!apiservice_submit_request(request, sizeof(request),
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.notifications);
}

/* Submit one request, run the task and check that exactly one response was
 * submitted. Returns the response length. */
static size_t submit_and_run(const uint8_t *request, uint16_t request_len,
                             size_t capacity) {
    const uint32_t calls = g_apiservice_task_fake.response_calls;

    TEST_ASSERT_TRUE(apiservice_submit_request(request, request_len,
                                                   capacity));
    TEST_ASSERT_EQ_INT(calls, g_apiservice_task_fake.response_calls);
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(calls + 1u, g_apiservice_task_fake.response_calls);
    return g_apiservice_task_fake.response_len;
}

static void task_expect(const uint8_t *request, uint16_t request_len,
                        const uint8_t *expected, uint16_t expected_len) {
    TEST_ASSERT_EQ_INT(expected_len,
                       submit_and_run(request, request_len, TASK_TEST_CAPACITY));
    TEST_ASSERT_BYTES_EQ(expected, g_apiservice_task_fake.response,
                         expected_len);
}

static void task_expect_error(const uint8_t *request, uint16_t request_len,
                              uint8_t error_code) {
    const uint8_t expected[] = {
        APISERVICE_OP_ERROR, request[1], error_code, 0x00,
    };

    task_expect(request, request_len, expected, sizeof(expected));
}

static void task_set_u8_ok(uint8_t request_id, const char *path, uint8_t value) {
    uint8_t request[64];
    const uint8_t expected[] = { APISERVICE_OP_OK, request_id };

    task_expect(request,
                make_set(request, request_id, path,
                         APISERVICE_VALUE_TYPE_U8, &value, 1u),
                expected, sizeof(expected));
}

static void task_get_u8(uint8_t request_id, const char *path, uint8_t value) {
    uint8_t request[64];
    const uint8_t expected[] = {
        APISERVICE_OP_VALUE, request_id, APISERVICE_VALUE_TYPE_U8, 1u, value,
    };

    task_expect(request, make_get(request, request_id, path),
                expected, sizeof(expected));
}

static void test_set_response_handler_receives_the_response(void) {
    const uint8_t unknown[] = { 0x04, 0x9f };

    apiservice_set_response_handler(apiservice_task_fake_response_handler);
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.response_calls);
    task_expect_error(unknown, sizeof(unknown),
                      APISERVICE_ERROR_UNKNOWN_OPERATION);
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.response_calls);
}

static void test_task_copies_the_request(void) {
    uint8_t request[64];
    const uint16_t request_len = make_get(request, 0xa0, "test.u8_rw");
    const uint8_t expected[] = {
        APISERVICE_OP_VALUE, 0xa0, APISERVICE_VALUE_TYPE_U8, 1u, 0x11,
    };

    apiservice_test_use_table();
    apiservice_test_u8_rw = 0x11u;
    TEST_ASSERT_TRUE(apiservice_submit_request(request, request_len,
                                                   TASK_TEST_CAPACITY));
    /* The request is only borrowed for the call. */
    memset(request, 0xff, sizeof(request));
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(sizeof(expected), g_apiservice_task_fake.response_len);
    TEST_ASSERT_BYTES_EQ(expected, g_apiservice_task_fake.response,
                         sizeof(expected));
}

static void test_task_refuses_a_second_request_until_the_first_is_handled(void) {
    uint8_t first[64];
    uint8_t second[64];
    const uint16_t first_len = make_get(first, 0xa1, "test.u8_rw");
    const uint16_t second_len = make_get(second, 0xa2, "test.u8_r");
    const uint32_t calls = g_apiservice_task_fake.response_calls;

    apiservice_test_use_table();
    apiservice_test_u8_rw = 1u;
    apiservice_test_u8_r = 2u;
    TEST_ASSERT_TRUE(apiservice_submit_request(first, first_len,
                                                   TASK_TEST_CAPACITY));
    TEST_ASSERT_TRUE(!apiservice_submit_request(second, second_len,
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notifications);

    /* Only the first request is answered. */
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(calls + 1u, g_apiservice_task_fake.response_calls);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             APISERVICE_OP_VALUE, 0xa1,
                             APISERVICE_VALUE_TYPE_U8, 1u, 1u }),
                         g_apiservice_task_fake.response, 5u);

    /* After the response, the next request is accepted. */
    task_expect(second, second_len,
                ((const uint8_t[]){ APISERVICE_OP_VALUE, 0xa2,
                                    APISERVICE_VALUE_TYPE_U8, 1u, 2u }),
                5u);
}

static void test_task_answers_every_request_once(void) {
    uint8_t request[64];
    uint16_t request_len;
    const uint8_t too_short[] = { APISERVICE_OP_GET };
    const uint8_t unknown[] = { 0x04, 0xa5 };

    apiservice_test_use_table();
    request_len = make_get(request, 0xa3, "no.such_path");
    task_expect_error(request, request_len, APISERVICE_ERROR_UNKNOWN_PATH);
    request_len = make_get(request, 0xa4, "test.u8_rw.");
    task_expect_error(request, request_len, APISERVICE_ERROR_MALFORMED_MESSAGE);
    task_expect_error(unknown, sizeof(unknown),
                      APISERVICE_ERROR_UNKNOWN_OPERATION);
    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    request_len = make_get(request, 0xa6, "test.error_fn");
    task_expect_error(request, request_len, APISERVICE_ERROR_BUSY);
    apiservice_test_error_code = 0u;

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
    const uint32_t calls = g_apiservice_task_fake.response_calls;

    g_apiservice_task_fake.notifications = 1u;
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(calls, g_apiservice_task_fake.response_calls);
}

/* A SET request that fills the request buffer exactly: a long path and a
 * string value. One byte more is refused. */
static void test_task_request_buffer_size(void) {
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES + 1u];
    uint16_t len = 0u;
    const uint8_t path_len = (uint8_t)((APISERVICE_MAX_MESSAGE_BYTES - 5u) / 2u);
    const uint8_t value_len =
        (uint8_t)(APISERVICE_MAX_MESSAGE_BYTES - 5u - path_len);

    apiservice_test_use_table();
    request[len++] = APISERVICE_OP_SET;
    request[len++] = 0xb0;
    request[len++] = path_len;
    memcpy(&request[len], "test.", 5u);
    memset(&request[len + 5u], 'x', path_len - 5u);
    len = (uint16_t)(len + path_len);
    request[len++] = APISERVICE_VALUE_TYPE_STRING;
    request[len++] = value_len;
    memset(&request[len], 'v', value_len);
    len = (uint16_t)(len + value_len);
    TEST_ASSERT_EQ_INT(APISERVICE_MAX_MESSAGE_BYTES, len);

    task_expect_error(request, len, APISERVICE_ERROR_UNKNOWN_PATH);

    request[len] = 0u;
    TEST_ASSERT_TRUE(!apiservice_submit_request(request, len + 1u,
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_TRUE(!apiservice_submit_request(NULL, 0u,
                                                    TASK_TEST_CAPACITY));
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.notifications);
    task_get_u8(0xb1, "test.u8_rw", 1u);
}

/* The response is limited by the capacity that comes with the request, and
 * by the response buffer. A VALUE response is 4 bytes plus the value. */
static void test_task_response_capacity(void) {
    uint8_t request[64];
    const uint16_t u8_len = make_get(request, 0xb2, "test.u8_rw");
    const uint8_t internal_error[] = {
        APISERVICE_OP_ERROR, 0xb2, APISERVICE_ERROR_INTERNAL_ERROR, 0x00,
    };

    apiservice_test_use_table();
    /* VALUE u8 is 5 bytes. */
    TEST_ASSERT_EQ_INT(4u, submit_and_run(request, u8_len, 4u));
    TEST_ASSERT_BYTES_EQ(internal_error, g_apiservice_task_fake.response, 4u);
    TEST_ASSERT_EQ_INT(5u, submit_and_run(request, u8_len, 5u));

    /* A capacity larger than the response buffer is limited to it. */
    const uint16_t string_len = make_get(request, 0xb3, "test.string_fn");
    apiservice_test_string_len = APISERVICE_MAX_MESSAGE_BYTES - 4u;
    TEST_ASSERT_EQ_INT(APISERVICE_MAX_MESSAGE_BYTES,
                       submit_and_run(request, string_len, 1000u));
    TEST_ASSERT_EQ_INT('a', g_apiservice_task_fake.response[
                                APISERVICE_MAX_MESSAGE_BYTES - 1u]);
    apiservice_test_string_len = APISERVICE_MAX_MESSAGE_BYTES - 3u;
    TEST_ASSERT_EQ_INT(4u, submit_and_run(request, string_len, 1000u));
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INTERNAL_ERROR,
                       g_apiservice_task_fake.response[2]);
}

/* SET followed by GET on the same path, many times, while the request_id
 * wraps. */
static void test_task_request_sequence_and_request_id_wrap(void) {
    uint8_t request_id = 0xf0u;

    apiservice_test_use_table();
    for (unsigned int i = 0u; i < 40u; i++) {
        const uint8_t value = (uint8_t)(i * 3u);

        task_set_u8_ok(request_id++, "test.u8_rw", value);
        TEST_ASSERT_EQ_INT(value, apiservice_test_u8_rw);
        task_get_u8(request_id++, "test.u8_rw", value);
    }
    /* 80 requests from 0xf0: the request_id passed 0xff and 0x00. */
    TEST_ASSERT_EQ_INT(0x40, request_id);
    task_get_u8(0xff, "test.u8_rw", 117u);
    task_get_u8(0x00, "test.u8_rw", 117u);
}

/* Error detail */

static void test_set_function_detail_is_sent_with_the_error(void) {
    apiservice_test_use_table();
    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    apiservice_test_error_detail = "stop the stream first";
    expect_set_error_detail(0xa0, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 5 }, 1u,
                            APISERVICE_ERROR_BUSY, "stop the stream first");
}

static void test_get_function_detail_is_sent_with_the_error(void) {
    uint8_t request[32];

    apiservice_test_use_table();
    apiservice_test_error_code = APISERVICE_ERROR_INTERNAL_ERROR;
    apiservice_test_error_detail = "sensor not answering";
    expect_error_detail(request, make_get(request, 0xa1, "test.error_fn"),
                        APISERVICE_ERROR_INTERNAL_ERROR,
                        "sensor not answering");
}

static void test_detail_is_ignored_on_success_and_cleared_per_request(void) {
    apiservice_test_use_table();
    apiservice_test_error_detail = "not an error";
    expect_set_ok(0xa2, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                  (const uint8_t[]){ 7 }, 1u);
    TEST_ASSERT_EQ_INT(7, apiservice_test_error_value);

    /* The detail of an earlier request is not sent with a later error. */
    apiservice_test_error_detail = "first";
    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    expect_set_error_detail(0xa3, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 7 }, 1u,
                            APISERVICE_ERROR_BUSY, "first");
    apiservice_test_error_detail = NULL;
    expect_set_error(0xa4, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 7 }, 1u, APISERVICE_ERROR_BUSY);
}

static void test_detail_outside_a_request_is_ignored(void) {
    apiservice_test_use_table();
    apiservice_error_detail("outside");
    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    expect_set_error(0xa5, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                     (const uint8_t[]){ 7 }, 1u, APISERVICE_ERROR_BUSY);
}

static void test_long_detail_is_cut_to_the_message_limit(void) {
    char long_detail[APISERVICE_MAX_MESSAGE_BYTES + 37u];
    char expected[APISERVICE_ERROR_DETAIL_MAX_BYTES + 1u];

    memset(long_detail, 'x', sizeof(long_detail) - 1u);
    long_detail[sizeof(long_detail) - 1u] = '\0';
    memset(expected, 'x', APISERVICE_ERROR_DETAIL_MAX_BYTES);
    expected[APISERVICE_ERROR_DETAIL_MAX_BYTES] = '\0';
    apiservice_test_use_table();
    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    apiservice_test_error_detail = long_detail;
    expect_set_error_detail(0xa6, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 7 }, 1u,
                            APISERVICE_ERROR_BUSY, expected);
    /* The longest ERROR fills the message limit. */
    TEST_ASSERT_EQ_INT(APISERVICE_MAX_MESSAGE_BYTES, 4u + strlen(expected));
}

static void test_detail_is_never_cut_inside_a_utf8_character(void) {
    /* D - 1 ASCII bytes and a two-byte character: D + 1 bytes, one too many,
     * with D the longest detail. The character is left out whole. */
    const size_t max = APISERVICE_ERROR_DETAIL_MAX_BYTES;
    char detail[APISERVICE_ERROR_DETAIL_MAX_BYTES + 4u];
    char expected[APISERVICE_ERROR_DETAIL_MAX_BYTES + 4u];

    memset(detail, 'a', max - 1u);
    memcpy(&detail[max - 1u], "\xc3\xa9", 3u);
    memcpy(expected, detail, max - 1u);
    expected[max - 1u] = '\0';
    apiservice_test_use_table();
    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    apiservice_test_error_detail = detail;
    expect_set_error_detail(0xa7, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 7 }, 1u,
                            APISERVICE_ERROR_BUSY, expected);

    /* D - 2 ASCII bytes and the character: D bytes, it fits. */
    memset(detail, 'a', max - 2u);
    memcpy(&detail[max - 2u], "\xc3\xa9", 3u);
    expect_set_error_detail(0xa8, "test.error_fn", APISERVICE_VALUE_TYPE_U8,
                            (const uint8_t[]){ 7 }, 1u,
                            APISERVICE_ERROR_BUSY, detail);
}

static void test_detail_is_cut_to_the_response_capacity(void) {
    uint8_t request[32];
    uint8_t response[10];
    size_t response_len = 0u;
    const uint16_t request_len = make_set(request, 0xa9, "test.error_fn",
                                          APISERVICE_VALUE_TYPE_U8,
                                          (const uint8_t[]){ 7 }, 1u);

    apiservice_test_use_table();
    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    apiservice_test_error_detail = "abcd\xc3\xa9" "fgh";
    TEST_ASSERT_TRUE(apiservice_handle_request_message(
        request, request_len, response, sizeof(response), &response_len));
    /* 6 bytes of room: "abcd" and the whole two-byte character. */
    TEST_ASSERT_EQ_INT(10u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             APISERVICE_OP_ERROR, 0xa9,
                             APISERVICE_ERROR_BUSY, 6,
                             'a', 'b', 'c', 'd', 0xc3, 0xa9 }),
                         response, 10u);

    /* 5 bytes of room: the character does not fit and is left out. */
    TEST_ASSERT_TRUE(apiservice_handle_request_message(
        request, request_len, response, 9u, &response_len));
    TEST_ASSERT_EQ_INT(8u, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             APISERVICE_OP_ERROR, 0xa9,
                             APISERVICE_ERROR_BUSY, 4,
                             'a', 'b', 'c', 'd' }),
                         response, 8u);
}

/* NOTIFY. These run after the task tests: the task is started and the
 * response handler is set. */

static void reset_notify_fake(void) {
    g_apiservice_task_fake.notify_busy = false;
    g_apiservice_task_fake.notify_calls = 0u;
    g_apiservice_task_fake.notify_taken = 0u;
    g_apiservice_task_fake.notify_len = 0u;
    g_apiservice_task_fake.order_len = 0u;
    g_apiservice_task_fake.notifications = 0u;
}

static void expect_notify_u8(const char *path, uint8_t value) {
    uint8_t expected[64];
    const size_t path_len = strlen(path);

    expected[0] = APISERVICE_OP_NOTIFY;
    expected[1] = (uint8_t)path_len;
    memcpy(&expected[2], path, path_len);
    expected[2 + path_len] = APISERVICE_VALUE_TYPE_U8;
    expected[3 + path_len] = 1u;
    expected[4 + path_len] = value;
    TEST_ASSERT_EQ_INT(5u + path_len, g_apiservice_task_fake.notify_len);
    TEST_ASSERT_BYTES_EQ(expected, g_apiservice_task_fake.notify,
                         5u + path_len);
}

static void test_notify_waits_for_a_notify_handler(void) {
    apiservice_test_use_table();
    reset_notify_fake();
    apiservice_set_notify_handler(NULL);

    apiservice_notify("test.u8_rw");
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notifications);
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.notify_calls);

    apiservice_set_notify_handler(apiservice_task_fake_notify_handler);
    apiservice_notify_handler_ready();
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_rw", 1u);
}

static void test_notify_sends_the_latest_value_once(void) {
    apiservice_test_use_table();
    reset_notify_fake();

    apiservice_test_u8_rw = 3u;
    apiservice_notify("test.u8_rw");
    apiservice_test_u8_rw = 9u;
    apiservice_notify("test.u8_rw");
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_rw", 9u);

    /* Nothing is left pending. */
    apiservice_notify_handler_ready();
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notify_calls);
}

static void test_notify_unknown_or_unreadable_path_is_ignored(void) {
    apiservice_test_use_table();
    reset_notify_fake();

    apiservice_notify("test.missing");
    apiservice_notify("test.u8_w");
    apiservice_notify(NULL);
    TEST_ASSERT_EQ_INT(3u, apiservice_notify_get_ignored());
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.notifications);
}

static void test_notify_stays_pending_while_the_handler_is_busy(void) {
    apiservice_test_use_table();
    reset_notify_fake();

    g_apiservice_task_fake.notify_busy = true;
    apiservice_notify("test.u8_rw");
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notify_calls);
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.notify_taken);

    /* The value changes meanwhile: the latest one is sent. */
    apiservice_test_u8_rw = 4u;
    g_apiservice_task_fake.notify_busy = false;
    apiservice_notify_handler_ready();
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_rw", 4u);
}

static void test_set_that_notifies_answers_before_the_notify(void) {
    uint8_t request[64];
    const uint8_t value = 5u;
    const uint8_t expected[] = { APISERVICE_OP_OK, 0xb0 };

    apiservice_test_use_table();
    reset_notify_fake();
    task_expect(request,
                make_set(request, 0xb0, "test.u8_notify",
                         APISERVICE_VALUE_TYPE_U8, &value, 1u),
                expected, sizeof(expected));
    TEST_ASSERT_EQ_INT(2u, g_apiservice_task_fake.order_len);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"RN",
                         (const uint8_t *)g_apiservice_task_fake.order, 2u);
    /* The SET does not notify its own path, only the one it changed. */
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_r", 5u);
}

static void test_cmd_that_notifies_answers_before_the_notify(void) {
    uint8_t request[64];
    const uint8_t expected[] = {
        APISERVICE_OP_VALUE, 0xb1, APISERVICE_VALUE_TYPE_U8, 0x01, 8,
    };

    apiservice_test_use_table();
    reset_notify_fake();
    task_expect(request, make_cmd(request, 0xb1, "test.u8_r"),
                expected, sizeof(expected));
    TEST_ASSERT_EQ_INT(2u, g_apiservice_task_fake.order_len);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"RN",
                         (const uint8_t *)g_apiservice_task_fake.order, 2u);
    /* The NOTIFY is of the state test.u8_r, read with its get function. */
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_r", 8u);
}

static void test_notify_with_a_failing_get_is_dropped(void) {
    apiservice_test_use_table();
    reset_notify_fake();

    apiservice_test_error_code = APISERVICE_ERROR_BUSY;
    apiservice_notify("test.error_fn");
    apiservice_notify("test.u8_rw");
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, apiservice_notify_get_dropped());
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notify_taken);
    expect_notify_u8("test.u8_rw", 1u);
}

static void test_notify_too_large_for_a_message_is_dropped(void) {
    apiservice_test_use_table();
    reset_notify_fake();

    apiservice_test_string_len = 100u;
    apiservice_notify("test.string_fn");
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, apiservice_notify_get_dropped());
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.notify_calls);
}

static void test_notify_null_value(void) {
    const uint8_t expected[] = {
        APISERVICE_OP_NOTIFY, 9u,
        't', 'e', 's', 't', '.', 'n', 'u', 'l', 'l',
        APISERVICE_VALUE_TYPE_NULL, 0x00,
    };

    use_null_table();
    reset_notify_fake();

    apiservice_notify("test.null");
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(0u, apiservice_notify_get_dropped());
    TEST_ASSERT_EQ_INT(1u, g_apiservice_task_fake.notify_taken);
    TEST_ASSERT_EQ_INT(sizeof(expected), g_apiservice_task_fake.notify_len);
    TEST_ASSERT_BYTES_EQ(expected, g_apiservice_task_fake.notify,
                         sizeof(expected));
}

static void test_notify_sends_every_pending_path(void) {
    apiservice_test_use_table();
    reset_notify_fake();

    apiservice_notify("test.u8_rw");
    apiservice_notify("test.bool_rw");
    apiservice_notify("test.u8_r");
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(3u, g_apiservice_task_fake.notify_taken);
}

static void test_notify_takes_paths_in_turn(void) {
    size_t first = 0u;
    size_t second = 0u;
    size_t third = 0u;

    apiservice_test_use_table();
    reset_notify_fake();

    /* A path whose NOTIFY is put back, because the handler was busy, does
     * not keep another pending path waiting. */
    apiservice_notify("test.u8_rw");
    apiservice_notify("test.bool_rw");
    TEST_ASSERT_TRUE(apiservice_notify_take(&first));
    apiservice_notify_restore(first);
    TEST_ASSERT_TRUE(apiservice_notify_take(&second));
    TEST_ASSERT_TRUE(second != first);
    TEST_ASSERT_TRUE(apiservice_notify_take(&third));
    TEST_ASSERT_EQ_INT(first, third);
    TEST_ASSERT_TRUE(!apiservice_notify_take(&third));
}

/* String validation */

#define INVALID_STRING_DETAIL "string has NUL or invalid UTF-8"

typedef struct {
    uint8_t bytes[6];
    uint8_t len;
} string_case_t;

static void test_string_validation_accepts_well_formed_utf8(void) {
    static const string_case_t cases[] = {
        { { 'a' }, 1u },
        { { 0x7f }, 1u },
        { { 0xc2, 0x80 }, 2u },                     /* U+0080 */
        { { 0xc3, 0xa5, 0xc3, 0xa4, 0xc3, 0xb6 }, 6u }, /* åäö */
        { { 0xdf, 0xbf }, 2u },                     /* U+07FF */
        { { 0xe0, 0xa0, 0x80 }, 3u },               /* U+0800 */
        { { 0xe2, 0x82, 0xac }, 3u },               /* U+20AC */
        { { 0xed, 0x9f, 0xbf }, 3u },               /* U+D7FF */
        { { 0xee, 0x80, 0x80 }, 3u },               /* U+E000 */
        { { 0xef, 0xbf, 0xbf }, 3u },               /* U+FFFF */
        { { 0xf0, 0x90, 0x80, 0x80 }, 4u },         /* U+10000 */
        { { 0xf0, 0x9f, 0x98, 0x80 }, 4u },         /* U+1F600 */
        { { 0xf4, 0x8f, 0xbf, 0xbf }, 4u },         /* U+10FFFF */
    };

    TEST_ASSERT_TRUE(apiservice_string_is_valid(NULL, 0u));
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); i++) {
        TEST_ASSERT_TRUE(apiservice_string_is_valid(cases[i].bytes,
                                                    cases[i].len));
    }
}

static void test_string_validation_rejects_malformed_utf8(void) {
    static const string_case_t cases[] = {
        { { 0x00 }, 1u },                   /* NUL */
        { { 'a', 0x00, 'b' }, 3u },         /* embedded NUL */
        { { 0x80 }, 1u },                   /* stray continuation */
        { { 0xbf }, 1u },
        { { 'a', 0x80 }, 2u },
        { { 0xc0, 0x80 }, 2u },             /* overlong NUL */
        { { 0xc1, 0xbf }, 2u },             /* overlong */
        { { 0xe0, 0x80, 0x80 }, 3u },
        { { 0xe0, 0x9f, 0xbf }, 3u },
        { { 0xf0, 0x80, 0x80, 0x80 }, 4u },
        { { 0xf0, 0x8f, 0xbf, 0xbf }, 4u },
        { { 0xed, 0xa0, 0x80 }, 3u },       /* U+D800 */
        { { 0xed, 0xbf, 0xbf }, 3u },       /* U+DFFF */
        { { 0xf4, 0x90, 0x80, 0x80 }, 4u }, /* U+110000 */
        { { 0xf5, 0x80, 0x80, 0x80 }, 4u },
        { { 0xfe }, 1u },
        { { 0xff }, 1u },
        { { 0xe5 }, 1u },                   /* Latin-1 å */
        { { 0xc2 }, 1u },                   /* truncated */
        { { 0xe2, 0x82 }, 2u },
        { { 0xf0, 0x9f, 0x98 }, 3u },
        { { 0xc2, 'a' }, 2u },              /* bad continuation */
        { { 0xe2, 0x82, 'a' }, 3u },
        { { 0xf0, 0x9f, 0x98, 'a' }, 4u },
    };

    TEST_ASSERT_TRUE(!apiservice_string_is_valid(NULL, 1u));
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); i++) {
        TEST_ASSERT_TRUE(!apiservice_string_is_valid(cases[i].bytes,
                                                     cases[i].len));
    }
}

static void test_set_and_cmd_reject_an_invalid_string(void) {
    static const uint8_t invalid[] = { 0xe5 };
    static const uint8_t aao[] = { 0xc3, 0xa5, 0xc3, 0xa4, 0xc3, 0xb6 };
    uint8_t request[64];

    apiservice_test_use_table();
    expect_set_ok(0xc0, "test.string_rw", APISERVICE_VALUE_TYPE_STRING,
                  aao, sizeof(aao));
    expect_get_value(0xc1, "test.string_rw", APISERVICE_VALUE_TYPE_STRING,
                     aao, sizeof(aao));

    /* The stored value is unchanged. */
    expect_set_error(0xc2, "test.string_rw", APISERVICE_VALUE_TYPE_STRING,
                     invalid, sizeof(invalid),
                     APISERVICE_ERROR_MALFORMED_MESSAGE);
    expect_get_value(0xc3, "test.string_rw", APISERVICE_VALUE_TYPE_STRING,
                     aao, sizeof(aao));

    /* The command is not called. */
    expect_error(request,
                 make_cmd_arg(request, 0xc4, "test.cmd_none",
                              APISERVICE_VALUE_TYPE_STRING,
                              invalid, sizeof(invalid)),
                 APISERVICE_ERROR_MALFORMED_MESSAGE);
    TEST_ASSERT_EQ_INT(0u, apiservice_test_cmd_calls);
}

static void test_get_and_cmd_do_not_send_an_invalid_string(void) {
    static const uint8_t with_nul[] = { 'a', 0x00, 'b' };
    static const uint8_t invalid[] = { 'a', 0xff };
    uint8_t request[64];

    apiservice_test_use_table();
    apiservice_test_set_string(with_nul, sizeof(with_nul));
    expect_error_detail(request, make_get(request, 0xc5, "test.string_fn"),
                        APISERVICE_ERROR_INTERNAL_ERROR, INVALID_STRING_DETAIL);
    expect_error_detail(request, make_cmd(request, 0xc6, "test.cmd_string"),
                        APISERVICE_ERROR_INTERNAL_ERROR, INVALID_STRING_DETAIL);

    apiservice_test_set_string(invalid, sizeof(invalid));
    expect_error_detail(request, make_get(request, 0xc7, "test.string_fn"),
                        APISERVICE_ERROR_INTERNAL_ERROR, INVALID_STRING_DETAIL);
    expect_error_detail(request, make_cmd(request, 0xc8, "test.cmd_string"),
                        APISERVICE_ERROR_INTERNAL_ERROR, INVALID_STRING_DETAIL);

    /* Invalid bytes that the owner put in an APISERVICE_STRING array. */
    apiservice_test_string_rw[0] = (char)0xff;
    apiservice_test_string_rw[1] = '\0';
    expect_error_detail(request, make_get(request, 0xc9, "test.string_rw"),
                        APISERVICE_ERROR_INTERNAL_ERROR, INVALID_STRING_DETAIL);
}

static void test_notify_with_an_invalid_string_is_dropped(void) {
    static const uint8_t invalid[] = { 0xc0, 0x80 };

    apiservice_test_use_table();
    reset_notify_fake();

    apiservice_test_set_string(invalid, sizeof(invalid));
    apiservice_notify("test.string_fn");
    apiservice_task_fake_run_until_blocked();
    TEST_ASSERT_EQ_INT(1u, apiservice_notify_get_dropped());
    TEST_ASSERT_EQ_INT(0u, g_apiservice_task_fake.notify_calls);
}

static void test_error_detail_with_invalid_utf8_is_empty(void) {
    const uint8_t *detail = NULL;

    apiservice_error_detail_begin();
    apiservice_error_detail("value %s", "\xff");
    TEST_ASSERT_EQ_INT(0u, apiservice_error_detail_get(&detail));

    /* A valid detail is kept. */
    apiservice_error_detail("v\xc3\xa4rde");
    TEST_ASSERT_EQ_INT(6u, apiservice_error_detail_get(&detail));
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"v\xc3\xa4rde", detail, 6u);
    apiservice_error_detail_end();
}

/* meta.schema_module lists the contract entry table by index: namespace,
 * ID, version and flags. */
static void test_meta_schema_module_lists_the_contracts(void) {
    uint8_t request[64];
    uint8_t index = 0u;
    static const uint8_t debug_entry[] = {
        5u, 'd', 'e', 'b', 'u', 'g',
        10u, 't', 'e', 's', 't', '.', 'd', 'e', 'b', 'u', 'g',
        2u, 0u, 0u,
    };
    static const uint8_t test_entry[] = {
        4u, 't', 'e', 's', 't',
        13u, 'b', 'i', 't', 'c', 'r', 'a', 'z', 'e', '.', 't', 'e', 's', 't',
        0u, 1u, APISERVICE_TRUSTED_WRITE,
    };
    uint8_t expected[64] = { APISERVICE_OP_VALUE, 0x61,
                             APISERVICE_VALUE_TYPE_BYTES, sizeof(debug_entry) };

    memcpy(&expected[4], debug_entry, sizeof(debug_entry));
    assert_apiservice_response(
        request, make_cmd_arg(request, 0x61, "meta.schema_module",
                              APISERVICE_VALUE_TYPE_U8, &index, 1u),
        expected, (uint16_t)(4u + sizeof(debug_entry)));

    index = 1u;
    expected[1] = 0x62;
    expected[3] = sizeof(test_entry);
    memcpy(&expected[4], test_entry, sizeof(test_entry));
    assert_apiservice_response(
        request, make_cmd_arg(request, 0x62, "meta.schema_module",
                              APISERVICE_VALUE_TYPE_U8, &index, 1u),
        expected, (uint16_t)(4u + sizeof(test_entry)));

    /* Past the end, and with the wrong argument type. */
    index = 2u;
    expect_error_detail(request,
                        make_cmd_arg(request, 0x63, "meta.schema_module",
                                     APISERVICE_VALUE_TYPE_U8, &index, 1u),
                        APISERVICE_ERROR_INVALID_VALUE, "index out of range");
    expect_error_detail(request, make_cmd(request, 0x64, "meta.schema_module"),
                        APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                        "expected u8, got none");
}

/* With no contract, the count is 0 and every index is out of range. */
static void test_meta_without_contracts(void) {
    uint8_t request[64];
    const uint8_t zero = 0u;

    apiservice_init_registry(apiservice_test_table, apiservice_test_table_count,
                             apiservice_test_cmd_table,
                             apiservice_test_cmd_table_count, NULL, 5u);
    expect_get_value(0x65, "meta.schema_module_count", APISERVICE_VALUE_TYPE_U8,
                     &zero, 1u);
    expect_error_detail(request,
                        make_cmd_arg(request, 0x66, "meta.schema_module",
                                     APISERVICE_VALUE_TYPE_U8, &zero, 1u),
                        APISERVICE_ERROR_INVALID_VALUE, "index out of range");
    apiservice_test_use_table();
}

int main(void) {
    /* Must run first: the registry has not been given a table yet. */
    test_no_table_answers_unknown_path();

    apiservice_test_use_table();
    test_protocol_constants_match_wire_values();
    test_get_schema_module_count_returns_u8_value();
    test_meta_schema_module_lists_the_contracts();
    test_meta_without_contracts();
    test_get_unknown_path_returns_unknown_path_error();
    test_get_upper_case_path_is_valid_path_syntax();
    test_set_path_returns_unknown_path_error_without_apiservice_schema();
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
    test_cmd_without_argument_answers_ok();
    test_cmd_with_argument_answers_ok();
    test_cmd_with_result_answers_value();
    test_cmd_with_argument_and_result();
    test_cmd_bytes_argument_and_result();
    test_cmd_and_state_namespaces();
    test_path_that_is_a_state_and_a_command();
    test_cmd_argument_type_mismatch();
    test_cmd_malformed();
    test_cmd_function_error_is_sent_unchanged();
    test_cmd_result_that_does_not_fit();
    test_encode_null_value();
    test_null_state_get_and_set();
    test_null_cmd_argument_and_result();
    apiservice_test_use_table();
    test_set_function_detail_is_sent_with_the_error();
    test_get_function_detail_is_sent_with_the_error();
    test_detail_is_ignored_on_success_and_cleared_per_request();
    test_detail_outside_a_request_is_ignored();
    test_long_detail_is_cut_to_the_message_limit();
    test_detail_is_never_cut_inside_a_utf8_character();
    test_detail_is_cut_to_the_response_capacity();

    test_submit_before_init_is_refused();
    test_init_creates_the_apiservice_task();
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
    test_cmd_that_notifies_answers_before_the_notify();
    test_notify_with_a_failing_get_is_dropped();
    test_notify_too_large_for_a_message_is_dropped();
    test_notify_null_value();
    test_notify_sends_every_pending_path();
    test_notify_takes_paths_in_turn();

    test_string_validation_accepts_well_formed_utf8();
    test_string_validation_rejects_malformed_utf8();
    test_set_and_cmd_reject_an_invalid_string();
    test_get_and_cmd_do_not_send_an_invalid_string();
    test_notify_with_an_invalid_string_is_dropped();
    test_error_detail_with_invalid_utf8_is_empty();

    /* An empty table again answers unknown_path. */
    apiservice_init_registry(NULL, 0u, NULL, 0u, NULL, 0u);
    test_no_table_answers_unknown_path();
    return 0;
}

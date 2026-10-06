#include "test_support.h"
#include "controlservice.h"
#include "value.h"

static void assert_control_response(const uint8_t *request,
                                    uint16_t request_len,
                                    const uint8_t *expected,
                                    uint16_t expected_len) {
    uint8_t response[32];
    uint16_t response_len = 99u;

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

static void test_cmd_path_returns_unknown_path_error_without_control_schema(void) {
    const uint8_t request[] = {
        CONTROLSERVICE_OP_CMD, 0x13, 0x09, 'a', 'p', 'p', '.', 'r', 'e', 's', 'e', 't',
    };
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_ERROR, 0x13, CONTROLSERVICE_ERROR_UNKNOWN_PATH, 0x00,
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
    uint16_t response_len = 99u;

    TEST_ASSERT_TRUE(!controlservice_handle_request_message(request,
                                                            sizeof(request),
                                                            response,
                                                            sizeof(response),
                                                            &response_len));
    TEST_ASSERT_EQ_INT(0, response_len);
}

int main(void) {
    test_protocol_constants_match_wire_values();
    test_get_schema_modules_returns_empty_table_bytes_value();
    test_get_unknown_path_returns_unknown_path_error();
    test_get_upper_case_path_is_valid_path_syntax();
    test_set_path_returns_unknown_path_error_without_control_schema();
    test_cmd_path_returns_unknown_path_error_without_control_schema();
    test_unknown_it_operation_returns_unknown_operation_error();
    test_malformed_path_with_request_id_returns_malformed_error();
    test_too_short_message_has_no_response();
    return 0;
}

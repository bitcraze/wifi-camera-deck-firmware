#include "test_support.h"
#include "golden_vectors.h"
#include "uartlink_frame.h"

#include <stdbool.h>
#include <string.h>

static void assert_encoder_matches_vector(uint8_t service,
                                          const uint8_t *payload,
                                          uint16_t payload_len,
                                          const uint8_t *expected,
                                          size_t expected_len) {
    uint8_t out[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t out_len = 0;

    const int result = uartlink_encode_frame(service, payload, payload_len,
                                            out, sizeof(out), &out_len);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    TEST_ASSERT_EQ_INT(expected_len, out_len);
    TEST_ASSERT_BYTES_EQ(expected, out, out_len);
}

static void test_encode_empty_normal_frame_shape(void) {
    uint8_t out[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t out_len = 0;

    const int result = uartlink_encode_frame(1, NULL, 0,
                                            out, sizeof(out), &out_len);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    TEST_ASSERT_EQ_INT(uartlink_golden_empty_service1_frame_len, out_len);
    TEST_ASSERT_BYTES_EQ(uartlink_golden_empty_service1_frame, out, out_len);
}

static void test_encode_establish_frame_shape(void) {
    const uint8_t payload[] = { 0x01, 0x22, 0x01, 0x01, 0x40, 0x00 };
    uint8_t out[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t out_len = 0;

    const int result = uartlink_encode_frame(UARTLINK_SERVICE_LINK_MANAGEMENT,
                                            payload, sizeof(payload),
                                            out, sizeof(out), &out_len);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    TEST_ASSERT_EQ_INT(uartlink_golden_establish_frame_len, out_len);
    TEST_ASSERT_BYTES_EQ(uartlink_golden_establish_frame, out, out_len);
}

static void test_required_golden_vectors_have_expected_shape(void) {
    TEST_ASSERT_EQ_INT(UARTLINK_FRAME_OVERHEAD + UARTLINK_NORMAL_MAX_PAYLOAD,
                       uartlink_golden_max_service1_frame_len);
    TEST_ASSERT_TRUE(uartlink_golden_establish_reply_frame_len >
                     UARTLINK_FRAME_OVERHEAD);
    TEST_ASSERT_EQ_INT(UARTLINK_FRAME_OVERHEAD + 4,
                       uartlink_golden_credit_update_frame_len);
    TEST_ASSERT_EQ_INT(uartlink_golden_establish_frame_len,
                       uartlink_golden_invalid_crc_frame_len);
    TEST_ASSERT_EQ_INT(UARTLINK_FRAME_OVERHEAD,
                       uartlink_golden_oversized_length_frame_len);
}

static void test_required_golden_vectors_match_encoder(void) {
    uint8_t max_payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    const uint8_t establish_reply_payload[] = {
        0x02, 0x22, 0x00, 0x01, 0x40, 0x00
    };
    const uint8_t credit_update_payload[] = { 0x08, 0x00, 0x01, 0x01 };

    for (size_t i = 0; i < sizeof(max_payload); i++) {
        max_payload[i] = (uint8_t)i;
    }

    assert_encoder_matches_vector(1, max_payload, sizeof(max_payload),
                                  uartlink_golden_max_service1_frame,
                                  uartlink_golden_max_service1_frame_len);
    assert_encoder_matches_vector(UARTLINK_SERVICE_LINK_MANAGEMENT,
                                  establish_reply_payload,
                                  sizeof(establish_reply_payload),
                                  uartlink_golden_establish_reply_frame,
                                  uartlink_golden_establish_reply_frame_len);
    assert_encoder_matches_vector(UARTLINK_SERVICE_LINK_MANAGEMENT,
                                  credit_update_payload,
                                  sizeof(credit_update_payload),
                                  uartlink_golden_credit_update_frame,
                                  uartlink_golden_credit_update_frame_len);
}

static void test_catalog_boot_and_rejection_golden_vectors_match_encoder(void)
{
    static const uint8_t get_count[] = { 0x03, 0x22 };
    static const uint8_t count[] = { 0x04, 0x22, 0x01 };
    static const uint8_t get_descriptor[] = { 0x05, 0x22, 0x00 };
    static const uint8_t minimum_descriptor[] = {
        0x06, 0x22, 0x00, 0x01, 0x00, 0x00, 0x01, 'a'
    };
    static const uint8_t maximum_descriptor[] = {
        0x06, 0x22, 0xff, 0xff, 0xff, 0xff, 0x18,
        'a','b','c','d','e','f','g','h','i','j','k','l',
        'm','n','o','p','q','r','s','t','u','v','w','x'
    };
    static const uint8_t boot_notice[] = { 0x07, 0x00 };
    static const uint8_t mtu_too_small[] = {
        0x02, 0x22, 0x01, 0x01, 0x40, 0x00
    };
    static const uint8_t no_common_version[] = {
        0x02, 0x22, 0x02, 0x01, 0x40, 0x00
    };

#define ASSERT_MANAGEMENT_VECTOR(payload, vector) \
    assert_encoder_matches_vector(UARTLINK_SERVICE_LINK_MANAGEMENT, \
                                  payload, sizeof(payload), vector, vector##_len)
    ASSERT_MANAGEMENT_VECTOR(get_count, uartlink_golden_get_service_count_frame);
    ASSERT_MANAGEMENT_VECTOR(count, uartlink_golden_service_count_frame);
    ASSERT_MANAGEMENT_VECTOR(get_descriptor,
                             uartlink_golden_get_service_descriptor_frame);
    ASSERT_MANAGEMENT_VECTOR(minimum_descriptor,
                             uartlink_golden_min_service_descriptor_frame);
    ASSERT_MANAGEMENT_VECTOR(maximum_descriptor,
                             uartlink_golden_max_service_descriptor_frame);
    ASSERT_MANAGEMENT_VECTOR(boot_notice, uartlink_golden_boot_notice_frame);
    ASSERT_MANAGEMENT_VECTOR(mtu_too_small,
                             uartlink_golden_mtu_too_small_reply_frame);
    ASSERT_MANAGEMENT_VECTOR(no_common_version,
                             uartlink_golden_no_common_version_reply_frame);
#undef ASSERT_MANAGEMENT_VECTOR
}

static void test_encode_rejects_too_small_output_buffer(void) {
    uint8_t out[3];
    size_t out_len = 99;

    const int result = uartlink_encode_frame(1, NULL, 0,
                                            out, sizeof(out), &out_len);

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BUFFER_TOO_SMALL, result);
    TEST_ASSERT_EQ_INT(0, out_len);
}

static void test_parser_accepts_frame_one_byte_at_a_time(void) {
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < uartlink_golden_establish_frame_len; i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     uartlink_golden_establish_frame[i],
                                                     &frame,
                                                     &frame_ready);

        TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
        TEST_ASSERT_EQ_INT(i == (uartlink_golden_establish_frame_len - 1u),
                           frame_ready);
    }

    TEST_ASSERT_TRUE(frame_ready);
    TEST_ASSERT_EQ_INT(UARTLINK_SERVICE_LINK_MANAGEMENT, frame.service);
    TEST_ASSERT_EQ_INT(6, frame.payload_len);
    TEST_ASSERT_BYTES_EQ(&uartlink_golden_establish_frame[6],
                         frame.payload,
                         frame.payload_len);
}

static void test_parser_resynchronizes_after_noise(void) {
    const uint8_t noise[] = { 0x11, 0xBC, 0x11, 0x22, 0xCD };
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < sizeof(noise); i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     noise[i],
                                                     &frame,
                                                     &frame_ready);

        TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
        TEST_ASSERT_TRUE(!frame_ready);
    }

    for (size_t i = 0; i < uartlink_golden_empty_service1_frame_len; i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     uartlink_golden_empty_service1_frame[i],
                                                     &frame,
                                                     &frame_ready);

        TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    }

    TEST_ASSERT_TRUE(frame_ready);
    TEST_ASSERT_EQ_INT(1, frame.service);
    TEST_ASSERT_EQ_INT(0, frame.payload_len);
    TEST_ASSERT_TRUE(parser.rx_resyncs > 0u);
}

static void test_parser_rejects_bad_crc(void) {
    uint8_t bad_frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int result = UARTLINK_OK;

    memcpy(bad_frame,
           uartlink_golden_establish_frame,
           uartlink_golden_establish_frame_len);
    bad_frame[uartlink_golden_establish_frame_len - 1u] ^= 0x55u;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < uartlink_golden_establish_frame_len; i++) {
        result = uartlink_feed_frame_parser(&parser,
                                           bad_frame[i],
                                           &frame,
                                           &frame_ready);
    }

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_CRC, result);
    TEST_ASSERT_TRUE(!frame_ready);
    TEST_ASSERT_EQ_INT(1, parser.rx_crc_errors);
}

static void test_parser_rejects_oversized_length(void) {
    const uint8_t bytes[] = {
        UARTLINK_MAGIC0, UARTLINK_MAGIC1, UARTLINK_FRAME_VERSION, 1,
        0x01, 0x01, 0x00, 0x00
    };
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int final_result = UARTLINK_OK;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < sizeof(bytes); i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     bytes[i],
                                                     &frame,
                                                     &frame_ready);

        if (result != UARTLINK_OK) {
            final_result = result;
        }
    }

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_LENGTH, final_result);
    TEST_ASSERT_TRUE(!frame_ready);
    TEST_ASSERT_EQ_INT(1, parser.rx_length_errors);
}

static void test_parser_rejects_invalid_crc_golden_vector(void) {
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int final_result = UARTLINK_OK;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < uartlink_golden_invalid_crc_frame_len; i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     uartlink_golden_invalid_crc_frame[i],
                                                     &frame,
                                                     &frame_ready);

        if (result != UARTLINK_OK) {
            final_result = result;
        }
    }

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_CRC, final_result);
    TEST_ASSERT_TRUE(!frame_ready);
    TEST_ASSERT_EQ_INT(1, parser.rx_crc_errors);
}

static void test_parser_rejects_oversized_length_golden_vector(void) {
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int final_result = UARTLINK_OK;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < uartlink_golden_oversized_length_frame_len; i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     uartlink_golden_oversized_length_frame[i],
                                                     &frame,
                                                     &frame_ready);

        if (result != UARTLINK_OK) {
            final_result = result;
        }
    }

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_LENGTH, final_result);
    TEST_ASSERT_TRUE(!frame_ready);
    TEST_ASSERT_EQ_INT(1, parser.rx_length_errors);
}

static void test_parser_recovers_from_bad_version_overlapping_magic(void) {
    const uint8_t prefix[] = { UARTLINK_MAGIC0, UARTLINK_MAGIC1, UARTLINK_MAGIC0 };
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int first_error = UARTLINK_OK;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < sizeof(prefix); i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     prefix[i],
                                                     &frame,
                                                     &frame_ready);

        if (result != UARTLINK_OK && first_error == UARTLINK_OK) {
            first_error = result;
        }
        TEST_ASSERT_TRUE(!frame_ready);
    }

    for (size_t i = 1; i < uartlink_golden_empty_service1_frame_len; i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     uartlink_golden_empty_service1_frame[i],
                                                     &frame,
                                                     &frame_ready);

        TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    }

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_VERSION, first_error);
    TEST_ASSERT_TRUE(frame_ready);
    TEST_ASSERT_EQ_INT(1, frame.service);
    TEST_ASSERT_EQ_INT(0, frame.payload_len);
    TEST_ASSERT_EQ_INT(1, parser.rx_version_errors);
}

static void test_parser_recovers_from_bad_crc_before_valid_frame(void) {
    uint8_t bad_frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int crc_errors_seen = 0;

    memcpy(bad_frame,
           uartlink_golden_establish_frame,
           uartlink_golden_establish_frame_len);
    bad_frame[uartlink_golden_establish_frame_len - 1u] ^= 0x55u;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < uartlink_golden_establish_frame_len; i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     bad_frame[i],
                                                     &frame,
                                                     &frame_ready);

        if (result == UARTLINK_ERR_BAD_CRC) {
            crc_errors_seen++;
        } else {
            TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
        }
        TEST_ASSERT_TRUE(!frame_ready);
    }

    for (size_t i = 0; i < uartlink_golden_empty_service1_frame_len; i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     uartlink_golden_empty_service1_frame[i],
                                                     &frame,
                                                     &frame_ready);

        TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    }

    TEST_ASSERT_EQ_INT(1, crc_errors_seen);
    TEST_ASSERT_TRUE(frame_ready);
    TEST_ASSERT_EQ_INT(1, frame.service);
    TEST_ASSERT_EQ_INT(0, frame.payload_len);
    TEST_ASSERT_EQ_INT(1, parser.rx_crc_errors);
}

static void test_parser_recovers_from_bad_crc_with_overlapping_magic(void) {
    const uint8_t bad_frame[] = {
        UARTLINK_MAGIC0, UARTLINK_MAGIC1, UARTLINK_FRAME_VERSION, 1,
        0x00, 0x00, 0x00, UARTLINK_MAGIC0
    };
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int crc_errors_seen = 0;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < sizeof(bad_frame); i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     bad_frame[i],
                                                     &frame,
                                                     &frame_ready);

        if (result == UARTLINK_ERR_BAD_CRC) {
            crc_errors_seen++;
        } else {
            TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
        }
        TEST_ASSERT_TRUE(!frame_ready);
    }

    for (size_t i = 1; i < uartlink_golden_empty_service1_frame_len; i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     uartlink_golden_empty_service1_frame[i],
                                                     &frame,
                                                     &frame_ready);

        TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    }

    TEST_ASSERT_EQ_INT(1, crc_errors_seen);
    TEST_ASSERT_TRUE(frame_ready);
    TEST_ASSERT_EQ_INT(1, frame.service);
    TEST_ASSERT_EQ_INT(0, frame.payload_len);
    TEST_ASSERT_EQ_INT(1, parser.rx_crc_errors);
}

static void test_parser_recovers_from_oversized_length_overlapping_magic(void) {
    const uint8_t prefix[] = {
        UARTLINK_MAGIC0, UARTLINK_MAGIC1, UARTLINK_FRAME_VERSION, 1,
        0x01, UARTLINK_MAGIC0
    };
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int length_errors_seen = 0;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < sizeof(prefix); i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     prefix[i],
                                                     &frame,
                                                     &frame_ready);

        if (result == UARTLINK_ERR_BAD_LENGTH) {
            length_errors_seen++;
        } else {
            TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
        }
        TEST_ASSERT_TRUE(!frame_ready);
    }

    for (size_t i = 1; i < uartlink_golden_empty_service1_frame_len; i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     uartlink_golden_empty_service1_frame[i],
                                                     &frame,
                                                     &frame_ready);

        TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    }

    TEST_ASSERT_EQ_INT(1, length_errors_seen);
    TEST_ASSERT_TRUE(frame_ready);
    TEST_ASSERT_EQ_INT(1, frame.service);
    TEST_ASSERT_EQ_INT(0, frame.payload_len);
    TEST_ASSERT_EQ_INT(1, parser.rx_length_errors);
}

static void test_parser_recovers_from_bad_length_with_full_magic_suffix(void) {
    const uint8_t bad_prefix[] = {
        UARTLINK_MAGIC0, UARTLINK_MAGIC1, UARTLINK_FRAME_VERSION, 1,
        UARTLINK_MAGIC0, UARTLINK_MAGIC1
    };
    const uint8_t valid_remainder[] = {
        UARTLINK_FRAME_VERSION, 1, 0x00, 0x00, 0x44, 0xC5
    };
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int length_errors_seen = 0;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < sizeof(bad_prefix); i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     bad_prefix[i],
                                                     &frame,
                                                     &frame_ready);

        if (result == UARTLINK_ERR_BAD_LENGTH) {
            length_errors_seen++;
        } else {
            TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
        }
        TEST_ASSERT_TRUE(!frame_ready);
    }

    for (size_t i = 0; i < sizeof(valid_remainder); i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     valid_remainder[i],
                                                     &frame,
                                                     &frame_ready);

        TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    }

    TEST_ASSERT_EQ_INT(1, length_errors_seen);
    TEST_ASSERT_TRUE(frame_ready);
    TEST_ASSERT_EQ_INT(1, frame.service);
    TEST_ASSERT_EQ_INT(0, frame.payload_len);
    TEST_ASSERT_EQ_INT(1, parser.rx_length_errors);
}

static void test_parser_recovers_from_bad_crc_with_full_magic_suffix(void) {
    const uint8_t bad_prefix[] = {
        UARTLINK_MAGIC0, UARTLINK_MAGIC1, UARTLINK_FRAME_VERSION, 1,
        0x00, 0x00, UARTLINK_MAGIC0, UARTLINK_MAGIC1
    };
    const uint8_t valid_remainder[] = {
        UARTLINK_FRAME_VERSION, 1, 0x00, 0x00, 0x44, 0xC5
    };
    uartlink_frame_parser_t parser;
    uartlink_frame_t frame;
    bool frame_ready = false;
    int crc_errors_seen = 0;

    uartlink_init_frame_parser(&parser, UARTLINK_NORMAL_MAX_PAYLOAD);

    for (size_t i = 0; i < sizeof(bad_prefix); i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     bad_prefix[i],
                                                     &frame,
                                                     &frame_ready);

        if (result == UARTLINK_ERR_BAD_CRC) {
            crc_errors_seen++;
        } else {
            TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
        }
        TEST_ASSERT_TRUE(!frame_ready);
    }

    for (size_t i = 0; i < sizeof(valid_remainder); i++) {
        const int result = uartlink_feed_frame_parser(&parser,
                                                     valid_remainder[i],
                                                     &frame,
                                                     &frame_ready);

        TEST_ASSERT_EQ_INT(UARTLINK_OK, result);
    }

    TEST_ASSERT_EQ_INT(1, crc_errors_seen);
    TEST_ASSERT_TRUE(frame_ready);
    TEST_ASSERT_EQ_INT(1, frame.service);
    TEST_ASSERT_EQ_INT(0, frame.payload_len);
    TEST_ASSERT_EQ_INT(1, parser.rx_crc_errors);
}

int main(void) {
    test_encode_empty_normal_frame_shape();
    test_encode_establish_frame_shape();
    test_required_golden_vectors_have_expected_shape();
    test_required_golden_vectors_match_encoder();
    test_catalog_boot_and_rejection_golden_vectors_match_encoder();
    test_encode_rejects_too_small_output_buffer();
    test_parser_accepts_frame_one_byte_at_a_time();
    test_parser_resynchronizes_after_noise();
    test_parser_rejects_bad_crc();
    test_parser_rejects_oversized_length();
    test_parser_rejects_invalid_crc_golden_vector();
    test_parser_rejects_oversized_length_golden_vector();
    test_parser_recovers_from_bad_version_overlapping_magic();
    test_parser_recovers_from_bad_crc_before_valid_frame();
    test_parser_recovers_from_bad_crc_with_overlapping_magic();
    test_parser_recovers_from_oversized_length_overlapping_magic();
    test_parser_recovers_from_bad_length_with_full_magic_suffix();
    test_parser_recovers_from_bad_crc_with_full_magic_suffix();
    return 0;
}

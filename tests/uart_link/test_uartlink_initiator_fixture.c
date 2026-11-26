#include "test_support.h"
#include "uartlink_initiator_fixture.h"
#include "uartlink_management.h"

#define TEST_SERVICE_HANDLE 1u

static int send_payload(uartlink_initiator_fixture_t *fixture,
                        const uint8_t *payload, uint16_t payload_len)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_frame(UARTLINK_SERVICE_LINK_MANAGEMENT,
                                             payload, payload_len,
                                             frame, sizeof(frame), &frame_len));
    int result = UARTLINK_OK;
    for (size_t i = 0u; i < frame_len; i++) {
        result = uartlink_initiator_fixture_receive_byte(fixture, frame[i]);
        if (result != UARTLINK_OK) {
            break;
        }
    }
    return result;
}

static void accept_establishment(uartlink_initiator_fixture_t *fixture)
{
    uint8_t request[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t request_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_establish(
                           fixture, request, sizeof(request), &request_len));
    const uint8_t reply[] = {
        UARTLINK_LINK_OP_ESTABLISH_REPLY,
        fixture->pending_transaction_id,
        UARTLINK_ESTABLISH_ACCEPTED,
        UARTLINK_LINK_VERSION_1,
        64u, 0u,
    };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_payload(fixture, reply, sizeof(reply)));
    TEST_ASSERT_TRUE(fixture->active);
}

static void test_establish_request_and_success(void)
{
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_frame_parser_t parser;
    uartlink_frame_t decoded;
    bool ready = false;

    uartlink_initiator_fixture_init(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_establish(
                           &fixture, frame, sizeof(frame), &frame_len));
    uartlink_init_frame_parser(&parser, UARTLINK_BOOTSTRAP_PAYLOAD_MTU);
    for (size_t i = 0u; i < frame_len; i++) {
        TEST_ASSERT_EQ_INT(UARTLINK_OK,
                           uartlink_feed_frame_parser(&parser, frame[i],
                                                      &decoded, &ready));
    }
    TEST_ASSERT_TRUE(ready);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){ 0x01, 0x01, 0x01, 0x01, 0x55, 0x00 }),
                         decoded.payload, decoded.payload_len);

    const uint8_t reply[] = { 0x02, 0x01, 0x00, 0x01, 0x40, 0x00 };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_payload(&fixture, reply, sizeof(reply)));
    TEST_ASSERT_TRUE(fixture.active);
    TEST_ASSERT_EQ_INT(1u, fixture.active_link_version);
    TEST_ASSERT_EQ_INT(64u, fixture.negotiated_payload);
}

static void test_unknown_rejection_status_is_forward_compatible(void)
{
    uartlink_initiator_fixture_t fixture;
    uint8_t request[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t request_len = 0u;
    uartlink_initiator_fixture_init(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_establish(
                           &fixture, request, sizeof(request), &request_len));
    const uint8_t reply[] = { 0x02, 0x01, 0x7f, 0x01, 0x40, 0x00 };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_payload(&fixture, reply, sizeof(reply)));
    TEST_ASSERT_TRUE(!fixture.active);
    TEST_ASSERT_TRUE(!fixture.faulted);
    TEST_ASSERT_EQ_INT(0x7f, fixture.last_establish_status);
    TEST_ASSERT_EQ_INT(UARTLINK_FIXTURE_PENDING_NONE, fixture.pending);
}

static void test_only_one_acknowledged_transaction_can_be_pending(void)
{
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_initiator_fixture_init(&fixture);
    accept_establishment(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           &fixture, frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_TRANSACTION_BUSY,
                       uartlink_initiator_fixture_make_get_service_descriptor(
                           &fixture, 0u, frame, sizeof(frame), &frame_len));
}

static void test_unknown_count_tlvs_are_accepted(void)
{
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_initiator_fixture_init(&fixture);
    accept_establishment(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           &fixture, frame, sizeof(frame), &frame_len));
    const uint8_t count[] = {
        UARTLINK_LINK_OP_SERVICE_COUNT, fixture.pending_transaction_id, 5u,
        0xe1u, 3u, 1u, 2u, 3u,
        0xe2u, 0u,
    };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_payload(&fixture, count, sizeof(count)));
    TEST_ASSERT_TRUE(fixture.service_count_known);
    TEST_ASSERT_EQ_INT(5u, fixture.service_count);
    TEST_ASSERT_TRUE(!fixture.faulted);
}

static void test_malformed_count_tlv_faults_active_link(void)
{
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_initiator_fixture_init(&fixture);
    accept_establishment(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           &fixture, frame, sizeof(frame), &frame_len));
    const uint8_t count[] = {
        UARTLINK_LINK_OP_SERVICE_COUNT, fixture.pending_transaction_id, 1u,
        0xe1u, 2u, 1u,
    };
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       send_payload(&fixture, count, sizeof(count)));
    TEST_ASSERT_TRUE(fixture.faulted);
}

static void test_establishment_clears_binding_identity(void)
{
    uartlink_initiator_fixture_t fixture;
    uartlink_initiator_fixture_init(&fixture);
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(
        &fixture, TEST_SERVICE_HANDLE));
    fixture.bindings[0].tx_credit = 1u;
    fixture.bindings[0].rx_credit = 1u;

    accept_establishment(&fixture);
    TEST_ASSERT_TRUE(!fixture.bindings[0].used);
    TEST_ASSERT_EQ_INT(0u, fixture.bindings[0].handle);
    TEST_ASSERT_EQ_INT(0u, fixture.bindings[0].tx_credit);
    TEST_ASSERT_EQ_INT(0u, fixture.bindings[0].rx_credit);
}

static void test_establish_preempts_old_pending_fixture_transaction(void)
{
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_initiator_fixture_init(&fixture);
    accept_establishment(&fixture);
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(
        &fixture, TEST_SERVICE_HANDLE));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           &fixture, frame, sizeof(frame), &frame_len));
    const uint8_t old_transaction_id = fixture.pending_transaction_id;

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_establish(
                           &fixture, frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_FIXTURE_PENDING_ESTABLISH, fixture.pending);
    TEST_ASSERT_TRUE(fixture.pending_transaction_id != old_transaction_id);
    TEST_ASSERT_TRUE(!fixture.active);
    TEST_ASSERT_TRUE(!fixture.bindings[0].used);
}

static void begin_descriptor_query(uartlink_initiator_fixture_t *fixture,
                                   uint8_t service_count, uint8_t ordinal)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_initiator_fixture_init(fixture);
    accept_establishment(fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           fixture, frame, sizeof(frame), &frame_len));
    const uint8_t count[] = {
        UARTLINK_LINK_OP_SERVICE_COUNT, fixture->pending_transaction_id,
        service_count,
    };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_payload(fixture, count, sizeof(count)));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_descriptor(
                           fixture, ordinal, frame, sizeof(frame), &frame_len));
}

static void assert_descriptor_rejected(const uint8_t *descriptor,
                                       uint16_t descriptor_len)
{
    uartlink_initiator_fixture_t fixture;
    begin_descriptor_query(&fixture, 1u, 0u);
    uint8_t payload[32];
    TEST_ASSERT_TRUE(descriptor_len <= sizeof(payload));
    memcpy(payload, descriptor, descriptor_len);
    payload[1] = fixture.pending_transaction_id;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       send_payload(&fixture, payload, descriptor_len));
    TEST_ASSERT_TRUE(fixture.faulted);
}

static void test_descriptor_contract_id_and_version_validation_matrix(void)
{
    static const uint8_t empty_id[] = { 0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00 };
    static const uint8_t too_long_id[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x19,
        'a','a','a','a','a','a','a','a','a','a','a','a','a',
        'a','a','a','a','a','a','a','a','a','a','a','a'
    };
    static const uint8_t leading_dot[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x02, '.', 'a'
    };
    static const uint8_t trailing_dot[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x02, 'a', '.'
    };
    static const uint8_t consecutive_dots[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x04, 'a', '.', '.', 'b'
    };
    static const uint8_t uppercase[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x01, 'A'
    };
    static const uint8_t nul[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x01, 0x00
    };
    static const uint8_t leading_underscore[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x02, '_', 'a'
    };
    static const uint8_t underscore_after_dot[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x04, 'a', '.', '_', 'b'
    };
    static const uint8_t experimental_nonzero_minor[] = {
        0x06, 0x00, 0x00, 0x01, 0x00, 0x01, 0x01, 'a'
    };
    static const uint8_t short_encoding[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x02, 'a'
    };
    static const uint8_t long_encoding[] = {
        0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x01, 'a', 'b'
    };

    assert_descriptor_rejected(empty_id, sizeof(empty_id));
    assert_descriptor_rejected(too_long_id, sizeof(too_long_id));
    assert_descriptor_rejected(leading_dot, sizeof(leading_dot));
    assert_descriptor_rejected(trailing_dot, sizeof(trailing_dot));
    assert_descriptor_rejected(consecutive_dots, sizeof(consecutive_dots));
    assert_descriptor_rejected(uppercase, sizeof(uppercase));
    assert_descriptor_rejected(nul, sizeof(nul));
    assert_descriptor_rejected(leading_underscore, sizeof(leading_underscore));
    assert_descriptor_rejected(underscore_after_dot, sizeof(underscore_after_dot));
    assert_descriptor_rejected(experimental_nonzero_minor,
                               sizeof(experimental_nonzero_minor));
    assert_descriptor_rejected(short_encoding, sizeof(short_encoding));
    assert_descriptor_rejected(long_encoding, sizeof(long_encoding));
}

static void test_descriptor_correlation_handle_and_uniqueness_validation(void)
{
    static const uint8_t zero_handle[] = {
        0x06, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 'a'
    };
    assert_descriptor_rejected(zero_handle, sizeof(zero_handle));

    uartlink_initiator_fixture_t fixture;
    begin_descriptor_query(&fixture, 2u, 0u);
    const uint8_t wrong_ordinal[] = {
        0x06, fixture.pending_transaction_id, 0x01, 0x01,
        0x01, 0x00, 0x01, 'a'
    };
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       send_payload(&fixture, wrong_ordinal, sizeof(wrong_ordinal)));

    begin_descriptor_query(&fixture, 2u, 0u);
    const uint8_t wrong_transaction[] = {
        0x06, (uint8_t)(fixture.pending_transaction_id + 1u), 0x00, 0x01,
        0x01, 0x00, 0x01, 'a'
    };
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       send_payload(&fixture, wrong_transaction,
                                    sizeof(wrong_transaction)));

    begin_descriptor_query(&fixture, 2u, 0u);
    const uint8_t first[] = {
        0x06, fixture.pending_transaction_id, 0x00, 0x05,
        0x01, 0x00, 0x01, 'a'
    };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_payload(&fixture, first, sizeof(first)));
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_descriptor(
                           &fixture, 1u, frame, sizeof(frame), &frame_len));
    const uint8_t duplicate_handle[] = {
        0x06, fixture.pending_transaction_id, 0x01, 0x05,
        0x01, 0x00, 0x01, 'b'
    };
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       send_payload(&fixture, duplicate_handle,
                                    sizeof(duplicate_handle)));
}

static void test_descriptor_accepts_contract_id_and_version_boundaries(void)
{
    uartlink_initiator_fixture_t fixture;
    begin_descriptor_query(&fixture, 2u, 0u);
    const uint8_t minimum[] = {
        0x06, fixture.pending_transaction_id, 0x00, 0x01,
        0x00, 0x00, 0x01, '0'
    };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_payload(&fixture, minimum, sizeof(minimum)));

    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_descriptor(
                           &fixture, 1u, frame, sizeof(frame), &frame_len));
    const uint8_t maximum[] = {
        0x06, fixture.pending_transaction_id, 0x01, 0xff,
        0xff, 0xff, 0x18,
        'a','b','c','d','e','f','g','h','i','j','k','l',
        'm','n','o','p','q','r','s','t','u','v','w','x'
    };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_payload(&fixture, maximum, sizeof(maximum)));
    TEST_ASSERT_TRUE(!fixture.faulted);
}

static void test_nonzero_boot_notice_transaction_is_rejected(void)
{
    uartlink_initiator_fixture_t fixture;
    uartlink_initiator_fixture_init(&fixture);
    accept_establishment(&fixture);
    const uint8_t boot_notice[] = { UARTLINK_LINK_OP_BOOT_NOTICE, 1u };
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       send_payload(&fixture, boot_notice, sizeof(boot_notice)));
    TEST_ASSERT_TRUE(fixture.faulted);
}

int main(void)
{
    test_establish_request_and_success();
    test_unknown_rejection_status_is_forward_compatible();
    test_only_one_acknowledged_transaction_can_be_pending();
    test_unknown_count_tlvs_are_accepted();
    test_malformed_count_tlv_faults_active_link();
    test_establishment_clears_binding_identity();
    test_establish_preempts_old_pending_fixture_transaction();
    test_descriptor_contract_id_and_version_validation_matrix();
    test_descriptor_correlation_handle_and_uniqueness_validation();
    test_descriptor_accepts_contract_id_and_version_boundaries();
    test_nonzero_boot_notice_transaction_is_rejected();
    return 0;
}

#include "test_support.h"
#include "uartlink.h"
#include "uartlink_initiator_fixture.h"
#include "uartlink_management.h"

#include <string.h>

static uartlink_service_descriptor_t make_descriptor(uint8_t handle,
                                                     const char *contract)
{
    uartlink_service_descriptor_t result = {
        .handle = handle,
        .major = 1u,
        .minor = 0u,
    };
    result.contract_id_len = (uint8_t)strlen(contract);
    memcpy(result.contract_id, contract, result.contract_id_len);
    return result;
}

static void init_target(uartlink_link_endpoint_t *target,
                        const uartlink_service_descriptor_t *catalog,
                        uartlink_service_state_t *states,
                        uint8_t count)
{
    const uartlink_target_config_t config = {
        .min_link_version = UARTLINK_LINK_VERSION_1,
        .max_link_version = UARTLINK_LINK_VERSION_1,
        .link_mtu = 64u,
        .catalog = catalog,
        .service_states = states,
        .service_count = count,
    };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_target_init(target, &config));
}

static int deliver_to_target(uartlink_link_endpoint_t *target,
                             const uint8_t *frame, size_t frame_len)
{
    int result = UARTLINK_OK;
    for (size_t i = 0u; i < frame_len; i++) {
        result = uartlink_receive_byte(target, frame[i]);
        if (result != UARTLINK_OK) {
            break;
        }
    }
    return result;
}

static int deliver_to_fixture(uartlink_initiator_fixture_t *fixture,
                              const uint8_t *frame, size_t frame_len)
{
    int result = UARTLINK_OK;
    for (size_t i = 0u; i < frame_len; i++) {
        result = uartlink_initiator_fixture_receive_byte(fixture, frame[i]);
        if (result != UARTLINK_OK) {
            break;
        }
    }
    return result;
}

static int deliver_payload_to_target(uartlink_link_endpoint_t *target,
                                     uint8_t service,
                                     const uint8_t *payload,
                                     uint16_t payload_len)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_frame(service, payload, payload_len,
                                             frame, sizeof(frame), &frame_len));
    return deliver_to_target(target, frame, frame_len);
}

static int pump_target(uartlink_link_endpoint_t *target,
                       uartlink_initiator_fixture_t *fixture)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_tx_info_t info;
    int result = uartlink_take_tx(target, frame, sizeof(frame), &frame_len, &info);
    if (result != UARTLINK_OK || frame_len == 0u) {
        return result == UARTLINK_OK ? UARTLINK_ERR_BAD_LENGTH : result;
    }
    result = deliver_to_fixture(fixture, frame, frame_len);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_ack_tx(target));
    return result;
}

static int send_establish(uartlink_initiator_fixture_t *fixture,
                          uartlink_link_endpoint_t *target,
                          uint8_t min_version, uint8_t max_version,
                          uint16_t max_mtu)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    int result = uartlink_initiator_fixture_make_establish_with(
        fixture, min_version, max_version, max_mtu,
        frame, sizeof(frame), &frame_len);
    if (result != UARTLINK_OK) {
        return result;
    }
    result = deliver_to_target(target, frame, frame_len);
    if (result != UARTLINK_OK) {
        return result;
    }
    return pump_target(target, fixture);
}

static void establish(uartlink_initiator_fixture_t *fixture,
                      uartlink_link_endpoint_t *target)
{
    uartlink_initiator_fixture_init(fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       send_establish(fixture, target, 1u, 1u, 64u));
    TEST_ASSERT_TRUE(fixture->active);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE, uartlink_get_state(target));
}

static void query_count(uartlink_initiator_fixture_t *fixture,
                        uartlink_link_endpoint_t *target)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           fixture, frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(target, frame, frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(target, fixture));
}

static void query_descriptor(uartlink_initiator_fixture_t *fixture,
                             uartlink_link_endpoint_t *target,
                             uint8_t ordinal)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_descriptor(
                           fixture, ordinal, frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(target, frame, frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(target, fixture));
}

static void test_establishment_activates_before_discovery_at_v1_mtu64(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = {
        make_descriptor(1u, "bitcraze.control"),
    };
    uartlink_service_state_t states[1];
    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);

    TEST_ASSERT_EQ_INT(1u, fixture.active_link_version);
    TEST_ASSERT_EQ_INT(64u, fixture.negotiated_payload);
    TEST_ASSERT_EQ_INT(1u, uartlink_get_active_link_version(&target));
    TEST_ASSERT_EQ_INT(64u, uartlink_get_negotiated_payload(&target));
    TEST_ASSERT_TRUE(!fixture.service_count_known);
}

static void test_establishment_rejections_and_diagnostics(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    init_target(&target, NULL, NULL, 0u);
    uartlink_initiator_fixture_init(&fixture);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 1u, 1u, 63u));
    TEST_ASSERT_EQ_INT(UARTLINK_ESTABLISH_MTU_TOO_SMALL,
                       fixture.last_establish_status);
    TEST_ASSERT_EQ_INT(1u, fixture.last_reported_version);
    TEST_ASSERT_EQ_INT(64u, fixture.last_reported_mtu);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE, uartlink_get_state(&target));

    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 0u, 0u, 0u));
    TEST_ASSERT_EQ_INT(UARTLINK_ESTABLISH_NO_COMMON_LINK_VERSION,
                       fixture.last_establish_status);
    TEST_ASSERT_EQ_INT(1u, fixture.last_reported_version);
    TEST_ASSERT_EQ_INT(64u, fixture.last_reported_mtu);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 2u, 3u, 64u));
    TEST_ASSERT_EQ_INT(UARTLINK_ESTABLISH_NO_COMMON_LINK_VERSION,
                       fixture.last_establish_status);
    TEST_ASSERT_EQ_INT(1u, fixture.last_reported_version);
}

static void test_failed_reestablishment_leaves_both_peers_inactive(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = {
        make_descriptor(1u, "bitcraze.control"),
    };
    uartlink_service_state_t states[1];
    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 1u, 1u, 31u));
    TEST_ASSERT_TRUE(!fixture.active);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE, uartlink_get_state(&target));
    TEST_ASSERT_EQ_INT(0u, uartlink_get_active_link_version(&target));
    TEST_ASSERT_EQ_INT(0u, uartlink_get_negotiated_payload(&target));
}

static void test_reestablishment_resets_credit_and_preserves_catalog(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = {
        make_descriptor(7u, "duplicate.contract"),
        make_descriptor(3u, "duplicate.contract"),
    };
    uartlink_service_state_t states[2];
    init_target(&target, catalog, states, 2u);
    establish(&fixture, &target);
    query_count(&fixture, &target);
    query_descriptor(&fixture, &target, 0u);
    const uint8_t first_session_handle = fixture.descriptors[0].handle;
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(
        &fixture, first_session_handle));

    uint8_t credit_frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t credit_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_credit_update(
                           &fixture, first_session_handle, 1u,
                           credit_frame, sizeof(credit_frame), &credit_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(&target, credit_frame, credit_len));
    TEST_ASSERT_EQ_INT(1u, uartlink_get_tx_credit(
                                    &target, first_session_handle));
    const uint16_t generation = uartlink_get_session_generation(&target);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 1u, 1u, 64u));
    TEST_ASSERT_TRUE(uartlink_get_session_generation(&target) > generation);
    TEST_ASSERT_EQ_INT(0u, uartlink_get_tx_credit(&target, 7u));
    query_count(&fixture, &target);
    TEST_ASSERT_EQ_INT(2u, fixture.service_count);
    query_descriptor(&fixture, &target, 0u);
    query_descriptor(&fixture, &target, 1u);
    TEST_ASSERT_EQ_INT(7u, fixture.descriptors[0].handle);
    TEST_ASSERT_EQ_INT(3u, fixture.descriptors[1].handle);
    TEST_ASSERT_EQ_INT(fixture.descriptors[0].contract_id_len,
                       fixture.descriptors[1].contract_id_len);
    TEST_ASSERT_BYTES_EQ(fixture.descriptors[0].contract_id,
                         fixture.descriptors[1].contract_id,
                         fixture.descriptors[0].contract_id_len);
}

static void test_repeated_partial_and_out_of_order_discovery(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = {
        make_descriptor(9u, "z.last"),
        make_descriptor(2u, "a.first"),
        make_descriptor(6u, "m.middle"),
        make_descriptor(4u, "b.second"),
    };
    uartlink_service_state_t states[4];
    init_target(&target, catalog, states, 4u);
    establish(&fixture, &target);
    query_count(&fixture, &target);
    TEST_ASSERT_EQ_INT(4u, fixture.service_count);

    query_descriptor(&fixture, &target, 3u);
    query_descriptor(&fixture, &target, 1u);
    query_descriptor(&fixture, &target, 3u);
    TEST_ASSERT_TRUE(!fixture.descriptor_present[0]);
    TEST_ASSERT_TRUE(fixture.descriptor_present[1]);
    TEST_ASSERT_TRUE(fixture.descriptor_present[3]);
    TEST_ASSERT_EQ_INT(4u, fixture.descriptors[3].handle);
    TEST_ASSERT_EQ_INT(2u, fixture.descriptors[1].handle);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE, uartlink_get_state(&target));
}

static void test_establish_preempts_pending_old_session_reply(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    init_target(&target, NULL, NULL, 0u);
    establish(&fixture, &target);

    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           &fixture, frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(&target, frame, frame_len));

    const uint8_t establish_payload[] = {
        UARTLINK_LINK_OP_ESTABLISH, 0x44u, 1u, 1u, 64u, 0u
    };
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       deliver_payload_to_target(
                           &target, UARTLINK_SERVICE_LINK_MANAGEMENT,
                           establish_payload, sizeof(establish_payload)));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE, uartlink_get_state(&target));

    uartlink_tx_info_t info;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&target, frame, sizeof(frame),
                                        &frame_len, &info));
    TEST_ASSERT_EQ_INT(UARTLINK_TX_KIND_LINK_MANAGEMENT, info.kind);
    uartlink_frame_parser_t parser;
    uartlink_frame_t decoded;
    bool ready = false;
    uartlink_init_frame_parser(&parser, UARTLINK_BOOTSTRAP_PAYLOAD_MTU);
    for (size_t i = 0u; i < frame_len; i++) {
        TEST_ASSERT_EQ_INT(UARTLINK_OK,
                           uartlink_feed_frame_parser(&parser, frame[i],
                                                      &decoded, &ready));
    }
    TEST_ASSERT_TRUE(ready);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             UARTLINK_LINK_OP_ESTABLISH_REPLY, 0x44u,
                             UARTLINK_ESTABLISH_ACCEPTED, 1u, 64u, 0u }),
                         decoded.payload, decoded.payload_len);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_ack_tx(&target));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&target, frame, sizeof(frame),
                                        &frame_len, &info));
    TEST_ASSERT_EQ_INT(0u, frame_len);
}

static void test_additional_acknowledged_request_faults_while_reply_pending(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    init_target(&target, NULL, NULL, 0u);
    establish(&fixture, &target);

    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           &fixture, frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(&target, frame, frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       deliver_payload_to_target(
                           &target, UARTLINK_SERVICE_LINK_MANAGEMENT,
                           (const uint8_t[]){
                               UARTLINK_LINK_OP_GET_SERVICE_COUNT,
                               fixture.pending_transaction_id
                           }, 2u));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));

    uartlink_tx_info_t info;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&target, frame, sizeof(frame),
                                        &frame_len, &info));
    TEST_ASSERT_EQ_INT(0u, frame_len);
    TEST_ASSERT_EQ_INT(UARTLINK_TX_KIND_NONE, info.kind);
}

static void test_invalid_descriptor_ordinal_faults_target(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = {
        make_descriptor(1u, "bitcraze.control"),
    };
    uartlink_service_state_t states[1];
    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);

    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_descriptor(
                           &fixture, 1u, frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       deliver_to_target(&target, frame, frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));
}

static void test_target_accepts_credited_service_frame_without_query_tracking(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = {
        make_descriptor(1u, "bitcraze.control"),
    };
    uartlink_service_state_t states[1];
    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_credit_update(&target, 1u, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(&target, &fixture));

    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_frame(
                           1u, (const uint8_t[]){ 0xa5 }, 1u,
                           frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(&target, frame, frame_len));
    uint8_t service = 0u;
    uint8_t payload[4];
    uint16_t payload_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_rx(&target, &service, payload,
                                        sizeof(payload), &payload_len));
    TEST_ASSERT_EQ_INT(1u, service);
    TEST_ASSERT_EQ_INT(1u, payload_len);
    TEST_ASSERT_EQ_INT(0xa5, payload[0]);
    TEST_ASSERT_TRUE(!fixture.service_count_known);
}

static void test_boot_notice_is_valid_inactive_and_active(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    init_target(&target, NULL, NULL, 0u);
    uartlink_initiator_fixture_init(&fixture);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_boot_notice(&target));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(&target, &fixture));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE, uartlink_get_state(&target));

    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 1u, 1u, 64u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_boot_notice(&target));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(&target, &fixture));
    TEST_ASSERT_TRUE(!fixture.active);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE, uartlink_get_state(&target));
}

static void test_bootstrap_and_active_payload_mtu_boundaries(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = {
        make_descriptor(1u, "bitcraze.control"),
    };
    uartlink_service_state_t states[1];
    init_target(&target, catalog, states, 1u);

    uint8_t payload[65] = { 0u };
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_NOT_ACTIVE,
                       deliver_payload_to_target(&target, 1u, payload, 8u));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE, uartlink_get_state(&target));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_LENGTH,
                       deliver_payload_to_target(&target, 1u, payload, 9u));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE, uartlink_get_state(&target));

    establish(&fixture, &target);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_credit_update(&target, 1u, 1u));
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(&fixture, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(&target, &fixture));
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_normal_frame(
                           &fixture, 1u, payload, 64u,
                           frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(&target, frame, frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE, uartlink_get_state(&target));

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_LENGTH,
                       deliver_payload_to_target(&target, 1u, payload, 65u));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));
}

static void test_establishment_version_and_mtu_boundaries(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    init_target(&target, NULL, NULL, 0u);
    uartlink_initiator_fixture_init(&fixture);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 0u, 1u, 64u));
    TEST_ASSERT_TRUE(fixture.active);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 1u, 2u, 65u));
    TEST_ASSERT_TRUE(fixture.active);
    TEST_ASSERT_EQ_INT(64u, fixture.negotiated_payload);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 1u, 1u, 63u));
    TEST_ASSERT_EQ_INT(UARTLINK_ESTABLISH_MTU_TOO_SMALL,
                       fixture.last_establish_status);
    TEST_ASSERT_TRUE(!fixture.active);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 2u, 2u, 64u));
    TEST_ASSERT_EQ_INT(UARTLINK_ESTABLISH_NO_COMMON_LINK_VERSION,
                       fixture.last_establish_status);

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       deliver_payload_to_target(
                           &target, UARTLINK_SERVICE_LINK_MANAGEMENT,
                           (const uint8_t[]){
                               UARTLINK_LINK_OP_ESTABLISH, 0x44, 2u, 1u, 64u, 0u
                           }, 6u));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE, uartlink_get_state(&target));
}

static void test_credit_boundaries_and_forbidden_decreases(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = { make_descriptor(1u, "a") };
    uartlink_service_state_t states[1];
    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       deliver_payload_to_target(
                           &target, 0u,
                           (const uint8_t[]){ 0x08, 0x00, 0x01, 0x00 }, 4u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       deliver_payload_to_target(
                           &target, 0u,
                           (const uint8_t[]){ 0x08, 0x00, 0x01, 0x01 }, 4u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       deliver_payload_to_target(
                           &target, 0u,
                           (const uint8_t[]){ 0x08, 0x00, 0x01, 0x7f }, 4u));
    TEST_ASSERT_EQ_INT(127u, uartlink_get_tx_credit(&target, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       deliver_payload_to_target(
                           &target, 0u,
                           (const uint8_t[]){ 0x08, 0x00, 0x01, 0x01 }, 4u));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));

    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       deliver_payload_to_target(
                           &target, 0u,
                           (const uint8_t[]){ 0x08, 0x00, 0x01, 0x80 }, 4u));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));

    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(&fixture, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_credit_update(&target, 1u, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(&target, &fixture));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_send_credit_update(&target, 1u, 0u));
}

static void test_session_reset_discards_pending_tx_rx_and_credit_state(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = { make_descriptor(1u, "a") };
    uartlink_service_state_t states[1];
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_tx_info_t info;

    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       deliver_payload_to_target(
                           &target, 0u,
                           (const uint8_t[]){ 0x08, 0x00, 0x01, 0x01 }, 4u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_normal_frame(
                           &target, 1u, (const uint8_t[]){ 0xaa }, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 1u, 1u, 64u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&target, frame, sizeof(frame),
                                        &frame_len, &info));
    TEST_ASSERT_EQ_INT(0u, frame_len);
    TEST_ASSERT_EQ_INT(0u, uartlink_get_tx_credit(&target, 1u));

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_credit_update(&target, 1u, 1u));
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(&fixture, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(&target, &fixture));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_normal_frame(
                           &fixture, 1u, (const uint8_t[]){ 0xbb }, 1u,
                           frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(&target, frame, frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 1u, 1u, 64u));
    uint8_t service = 0u;
    uint16_t payload_len = 99u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_rx(&target, &service, frame,
                                        sizeof(frame), &payload_len));
    TEST_ASSERT_EQ_INT(0u, payload_len);
    TEST_ASSERT_EQ_INT(0u, uartlink_get_rx_advertised_credit(&target, 1u));

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_credit_update(&target, 1u, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, send_establish(&fixture, &target, 1u, 1u, 64u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&target, frame, sizeof(frame),
                                        &frame_len, &info));
    TEST_ASSERT_EQ_INT(0u, frame_len);
    TEST_ASSERT_EQ_INT(0u, uartlink_get_rx_advertised_credit(&target, 1u));
}

static void test_link_fault_discards_pending_service_rx(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = { make_descriptor(1u, "a") };
    uartlink_service_state_t states[1];
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_credit_update(&target, 1u, 1u));
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(&fixture, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(&target, &fixture));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_normal_frame(
                           &fixture, 1u, (const uint8_t[]){ 0xa5u }, 1u,
                           frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(&target, frame, frame_len));

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_NO_CREDIT,
                       deliver_to_target(&target, frame, frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));
    TEST_ASSERT_EQ_INT(0u, states[0].rx_pending);
    TEST_ASSERT_EQ_INT(0u, states[0].rx_payload_len);
    TEST_ASSERT_EQ_INT(0u, states[0].rx_advertised_credit);

    uint8_t service = 0u;
    uint16_t payload_len = 99u;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_LINK_FAULT,
                       uartlink_take_rx(&target, &service, frame,
                                        sizeof(frame), &payload_len));
    TEST_ASSERT_EQ_INT(0u, payload_len);
}

static void test_forced_link_fault_discards_pending_service_rx(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = { make_descriptor(1u, "a") };
    uartlink_service_state_t states[1];
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_credit_update(&target, 1u, 1u));
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(&fixture, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, pump_target(&target, &fixture));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_normal_frame(
                           &fixture, 1u, (const uint8_t[]){ 0x5au }, 1u,
                           frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, deliver_to_target(&target, frame, frame_len));

    uartlink_force_fault(&target);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));
    TEST_ASSERT_EQ_INT(0u, states[0].rx_pending);
    TEST_ASSERT_EQ_INT(0u, states[0].rx_payload_len);
}

static void test_mandatory_reply_queue_failure_enters_link_fault(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = {
        make_descriptor(1u, "a"),
        make_descriptor(2u, "b"),
    };
    uartlink_service_state_t states[2];
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    init_target(&target, catalog, states, 2u);
    establish(&fixture, &target);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_credit_update(&target, 1u, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_send_credit_update(&target, 2u, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           &fixture, frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_TRANSACTION_BUSY,
                       deliver_to_target(&target, frame, frame_len));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));

    uartlink_tx_info_t info;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&target, frame, sizeof(frame),
                                        &frame_len, &info));
    TEST_ASSERT_EQ_INT(0u, frame_len);
    TEST_ASSERT_EQ_INT(UARTLINK_TX_KIND_NONE, info.kind);
}

static void test_link_fault_is_terminal_for_complete_frames(void)
{
    uartlink_link_endpoint_t target;
    uartlink_initiator_fixture_t fixture;
    uartlink_service_descriptor_t catalog[] = { make_descriptor(1u, "a") };
    uartlink_service_state_t states[1];

    init_target(&target, catalog, states, 1u);
    establish(&fixture, &target);
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       deliver_payload_to_target(
                           &target, UARTLINK_SERVICE_LINK_MANAGEMENT,
                           (const uint8_t[]){ UARTLINK_LINK_OP_BOOT_NOTICE, 0u },
                           2u));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_LINK_FAULT,
                       deliver_payload_to_target(
                           &target, UARTLINK_SERVICE_LINK_MANAGEMENT,
                           (const uint8_t[]){
                               UARTLINK_LINK_OP_ESTABLISH, 1u, 1u, 1u, 64u, 0u
                           }, 6u));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_LINK_FAULT,
                       deliver_payload_to_target(
                           &target, UARTLINK_SERVICE_LINK_MANAGEMENT,
                           (const uint8_t[]){
                               UARTLINK_LINK_OP_GET_SERVICE_COUNT, 2u
                           }, 2u));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_LINK_FAULT,
                       deliver_payload_to_target(
                           &target, 1u, (const uint8_t[]){ 0xa5u }, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&target));
}

int main(void)
{
    test_establishment_activates_before_discovery_at_v1_mtu64();
    test_establishment_rejections_and_diagnostics();
    test_failed_reestablishment_leaves_both_peers_inactive();
    test_reestablishment_resets_credit_and_preserves_catalog();
    test_repeated_partial_and_out_of_order_discovery();
    test_establish_preempts_pending_old_session_reply();
    test_additional_acknowledged_request_faults_while_reply_pending();
    test_invalid_descriptor_ordinal_faults_target();
    test_target_accepts_credited_service_frame_without_query_tracking();
    test_boot_notice_is_valid_inactive_and_active();
    test_bootstrap_and_active_payload_mtu_boundaries();
    test_establishment_version_and_mtu_boundaries();
    test_credit_boundaries_and_forbidden_decreases();
    test_session_reset_discards_pending_tx_rx_and_credit_state();
    test_link_fault_discards_pending_service_rx();
    test_forced_link_fault_discards_pending_service_rx();
    test_mandatory_reply_queue_failure_enters_link_fault();
    test_link_fault_is_terminal_for_complete_frames();
    return 0;
}

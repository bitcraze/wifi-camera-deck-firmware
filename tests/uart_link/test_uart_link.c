#include "test_support.h"
#include "uartlink.h"
#include "uartlink_management.h"

#include <string.h>

static uartlink_service_descriptor_t descriptor(uint8_t handle,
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

static uartlink_target_config_t config_for(
    const uartlink_service_descriptor_t *catalog,
    uartlink_service_state_t *states,
    uint8_t count)
{
    return (uartlink_target_config_t) {
        .min_link_version = UARTLINK_LINK_VERSION_1,
        .max_link_version = UARTLINK_LINK_VERSION_1,
        .link_mtu = 64u,
        .catalog = catalog,
        .service_states = states,
        .service_count = count,
    };
}

static void test_bootstrap_contract_and_operation_numbers(void)
{
    TEST_ASSERT_EQ_INT(1u, UARTLINK_BOOTSTRAP_FRAME_VERSION);
    TEST_ASSERT_EQ_INT(8u, UARTLINK_BOOTSTRAP_PAYLOAD_MTU);
    TEST_ASSERT_EQ_INT(0x01, UARTLINK_LINK_OP_ESTABLISH);
    TEST_ASSERT_EQ_INT(0x02, UARTLINK_LINK_OP_ESTABLISH_REPLY);
    TEST_ASSERT_EQ_INT(0x03, UARTLINK_LINK_OP_GET_SERVICE_COUNT);
    TEST_ASSERT_EQ_INT(0x04, UARTLINK_LINK_OP_SERVICE_COUNT);
    TEST_ASSERT_EQ_INT(0x05, UARTLINK_LINK_OP_GET_SERVICE_DESCRIPTOR);
    TEST_ASSERT_EQ_INT(0x06, UARTLINK_LINK_OP_SERVICE_DESCRIPTOR);
    TEST_ASSERT_EQ_INT(0x07, UARTLINK_LINK_OP_BOOT_NOTICE);
    TEST_ASSERT_EQ_INT(0x08, UARTLINK_LINK_OP_CREDIT_UPDATE);
}

static void test_establish_decode_and_reply_fit_bootstrap_mtu(void)
{
    const uint8_t establish[] = { 0x01, 0x22, 0x01, 0x01, 0x40, 0x00 };
    const uint8_t expected_reply[] = { 0x02, 0x22, 0x00, 0x01, 0x40, 0x00 };
    uartlink_link_management_message_t message;
    uint8_t out[UARTLINK_BOOTSTRAP_PAYLOAD_MTU];
    size_t out_len = 0u;

    TEST_ASSERT_TRUE(sizeof(establish) <= UARTLINK_BOOTSTRAP_PAYLOAD_MTU);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_decode_management(establish, sizeof(establish), &message));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_OP_ESTABLISH, message.op);
    TEST_ASSERT_EQ_INT(0x22, message.transaction_id);
    TEST_ASSERT_EQ_INT(1u, message.body.establish.min_link_version);
    TEST_ASSERT_EQ_INT(1u, message.body.establish.max_link_version);
    TEST_ASSERT_EQ_INT(64u, message.body.establish.max_link_mtu);

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_establish_reply(
                           0x22, UARTLINK_ESTABLISH_ACCEPTED, 1u, 64u,
                           out, sizeof(out), &out_len));
    TEST_ASSERT_EQ_INT(sizeof(expected_reply), out_len);
    TEST_ASSERT_BYTES_EQ(expected_reply, out, out_len);
    TEST_ASSERT_TRUE(out_len <= UARTLINK_BOOTSTRAP_PAYLOAD_MTU);
}

static void test_descriptor_maximum_payload_is_31_bytes(void)
{
    uartlink_service_descriptor_t service = {
        .handle = 9u,
        .major = 3u,
        .minor = 7u,
        .contract_id_len = UARTLINK_SERVICE_CONTRACT_ID_MAX_LEN,
        .contract_id = {
            'a','b','c','d','e','f','g','h','i','j','k','l',
            'm','n','o','p','q','r','s','t','u','v','w','x'
        },
    };
    uint8_t out[31];
    size_t out_len = 0u;

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_service_descriptor(
                           0x33, 4u, &service, out, sizeof(out), &out_len));
    TEST_ASSERT_EQ_INT(31u, out_len);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_OP_SERVICE_DESCRIPTOR, out[0]);
    TEST_ASSERT_EQ_INT(4u, out[2]);
    TEST_ASSERT_EQ_INT(9u, out[3]);
    TEST_ASSERT_EQ_INT(24u, out[6]);
}

static void test_service_count_tlvs_fill_selected_mtu(void)
{
    uint8_t tlvs[61];
    uint8_t out[64];
    size_t out_len = 0u;
    tlvs[0] = 0xa5u;
    tlvs[1] = 59u;
    memset(&tlvs[2], 0x5a, 59u);

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_service_count(
                           7u, 4u, tlvs, sizeof(tlvs), 64u,
                           out, sizeof(out), &out_len));
    TEST_ASSERT_EQ_INT(64u, out_len);
    TEST_ASSERT_EQ_INT(4u, out[2]);

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_PAYLOAD_TOO_LONG,
                       uartlink_encode_service_count(
                           7u, 4u, tlvs, sizeof(tlvs), 63u,
                           out, sizeof(out), &out_len));
    TEST_ASSERT_EQ_INT(0u, out_len);
}

static void test_service_count_encoder_rejects_malformed_tlvs(void)
{
    const uint8_t truncated_header[] = { 0x99 };
    const uint8_t truncated_value[] = { 0x99, 0x02, 0x01 };
    uint8_t out[64];
    size_t out_len = 0u;

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_encode_service_count(
                           1u, 0u, truncated_header, sizeof(truncated_header),
                           64u, out, sizeof(out), &out_len));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_encode_service_count(
                           1u, 0u, truncated_value, sizeof(truncated_value),
                           64u, out, sizeof(out), &out_len));
}

static void test_catalog_accepts_zero_and_more_than_three_entries(void)
{
    uartlink_link_endpoint_t endpoint;
    uartlink_target_config_t empty = config_for(NULL, NULL, 0u);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_target_init(&endpoint, &empty));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE, uartlink_get_state(&endpoint));

    uartlink_service_descriptor_t catalog[4] = {
        descriptor(9u, "z.last"),
        descriptor(2u, "a.first"),
        descriptor(7u, "m.middle"),
        descriptor(4u, "b.second"),
    };
    uartlink_service_state_t states[4];
    uartlink_target_config_t many = config_for(catalog, states, 4u);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_target_init(&endpoint, &many));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE, uartlink_get_state(&endpoint));
}

static void test_catalog_allows_duplicate_contracts_but_not_handles(void)
{
    uartlink_link_endpoint_t endpoint;
    uartlink_service_descriptor_t catalog[2] = {
        descriptor(1u, "same.contract"),
        descriptor(2u, "same.contract"),
    };
    uartlink_service_state_t states[2];
    uartlink_target_config_t config = config_for(catalog, states, 2u);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_target_init(&endpoint, &config));
    catalog[1].handle = catalog[0].handle;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_target_init(&endpoint, &config));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&endpoint));
}

static void test_target_init_rejects_invalid_static_configuration(void)
{
    uartlink_link_endpoint_t endpoint;
    uartlink_service_descriptor_t catalog = descriptor(1u, "valid.contract");
    uartlink_service_state_t state;
    uartlink_target_config_t config = config_for(&catalog, &state, 1u);

    config.link_mtu = UARTLINK_LINK_V1_MIN_MTU - 1u;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_target_init(&endpoint, &config));
    config = config_for(&catalog, &state, 1u);
    config.catalog = NULL;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_target_init(&endpoint, &config));
    config = config_for(&catalog, &state, 1u);
    config.min_link_version = 2u;
    config.max_link_version = 2u;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_target_init(&endpoint, &config));
}

static void test_credit_update_wire_value(void)
{
    const uint8_t expected[] = { 0x08, 0x00, 0x01, 0x01 };
    uint8_t out[4];
    size_t out_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_credit_update(1u, 1u,
                                                     out, sizeof(out), &out_len));
    TEST_ASSERT_BYTES_EQ(expected, out, sizeof(expected));

    uartlink_link_management_message_t message;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       uartlink_decode_management(
                           (const uint8_t[]){ 0x08, 0x01, 0x01, 0x01 },
                           4u, &message));
}

static void test_target_decoder_rejects_inbound_boot_notice(void)
{
    uartlink_link_management_message_t message;

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       uartlink_decode_management(
                           (const uint8_t[]){ UARTLINK_LINK_OP_BOOT_NOTICE, 0u },
                           2u, &message));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_MALFORMED_MANAGEMENT,
                       uartlink_decode_management(
                           (const uint8_t[]){ UARTLINK_LINK_OP_BOOT_NOTICE, 1u },
                           2u, &message));
}

static void test_credit_wire_boundaries(void)
{
    uint8_t out[4];
    size_t out_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_credit_update(1u, 0u,
                                                     out, sizeof(out), &out_len));
    TEST_ASSERT_EQ_INT(0u, out[3]);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_credit_update(1u, 1u,
                                                     out, sizeof(out), &out_len));
    TEST_ASSERT_EQ_INT(1u, out[3]);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_credit_update(255u, 127u,
                                                     out, sizeof(out), &out_len));
    TEST_ASSERT_EQ_INT(127u, out[3]);
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_encode_credit_update(1u, 128u,
                                                     out, sizeof(out), &out_len));
}

static void test_catalog_contract_boundaries(void)
{
    uartlink_link_endpoint_t endpoint;
    uartlink_service_state_t states[2];
    uartlink_service_descriptor_t catalog[2] = {
        descriptor(1u, "a"),
        descriptor(255u, "abcdefghijklmnopqrstuvwx"),
    };
    catalog[0].major = 0u;
    catalog[0].minor = 0u;
    catalog[1].major = 255u;
    catalog[1].minor = 255u;
    uartlink_target_config_t config = config_for(catalog, states, 2u);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_target_init(&endpoint, &config));

    catalog[1].contract_id_len = 25u;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_target_init(&endpoint, &config));
    catalog[1] = descriptor(255u, "a..b");
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_target_init(&endpoint, &config));
    catalog[1] = descriptor(255u, "a._b");
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_target_init(&endpoint, &config));
    catalog[1] = descriptor(255u, "valid");
    catalog[1].major = 0u;
    catalog[1].minor = 1u;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_target_init(&endpoint, &config));
    catalog[1].major = 1u;
    catalog[1].minor = 0u;
    catalog[1].handle = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartlink_target_init(&endpoint, &config));
}

static void test_catalog_count_boundaries(void)
{
    uartlink_link_endpoint_t endpoint;
    uartlink_service_descriptor_t catalog[255];
    uartlink_service_state_t states[255];
    for (uint16_t i = 0u; i < 255u; i++) {
        catalog[i] = descriptor((uint8_t)(i + 1u), "a");
    }
    uartlink_target_config_t config = config_for(catalog, states, 255u);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_target_init(&endpoint, &config));
}

int main(void)
{
    test_bootstrap_contract_and_operation_numbers();
    test_establish_decode_and_reply_fit_bootstrap_mtu();
    test_descriptor_maximum_payload_is_31_bytes();
    test_service_count_tlvs_fill_selected_mtu();
    test_service_count_encoder_rejects_malformed_tlvs();
    test_catalog_accepts_zero_and_more_than_three_entries();
    test_catalog_allows_duplicate_contracts_but_not_handles();
    test_target_init_rejects_invalid_static_configuration();
    test_credit_update_wire_value();
    test_target_decoder_rejects_inbound_boot_notice();
    test_credit_wire_boundaries();
    test_catalog_contract_boundaries();
    test_catalog_count_boundaries();
    return 0;
}

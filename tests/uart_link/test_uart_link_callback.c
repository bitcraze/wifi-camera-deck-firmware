#include "test_support.h"
#include "uartlink.h"
#include "uartlink_frame.h"
#include "uartlink_management.h"

#include <string.h>

typedef struct callback_fixture_t {
    uint32_t calls;
    uint8_t payload[16];
    uint16_t payload_len;
    uartlink_rx_action_t action;
} callback_fixture_t;

static uartlink_rx_action_t receive_callback(void *context,
                                             const uint8_t *payload,
                                             uint16_t payload_len)
{
    callback_fixture_t *fixture = context;
    TEST_ASSERT_TRUE(payload_len <= sizeof(fixture->payload));
    fixture->calls++;
    fixture->payload_len = payload_len;
    memcpy(fixture->payload, payload, payload_len);
    return fixture->action;
}

static void feed_packet(uartlink_link_endpoint_t *endpoint,
                        uint8_t service,
                        const uint8_t *payload,
                        uint16_t payload_len)
{
    uint8_t packet[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t packet_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_frame(service, payload, payload_len,
                                             packet, sizeof(packet),
                                             &packet_len));
    for (size_t i = 0u; i < packet_len; i++) {
        TEST_ASSERT_EQ_INT(UARTLINK_OK,
                           uartlink_receive_byte(endpoint, packet[i]));
    }
}

static void acknowledge_one_tx(uartlink_link_endpoint_t *endpoint)
{
    uint8_t packet[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t packet_len = 0u;
    uartlink_tx_info_t info;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(endpoint, packet, sizeof(packet),
                                        &packet_len, &info));
    TEST_ASSERT_TRUE(packet_len > 0u);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_ack_tx(endpoint));
}

static void establish(uartlink_link_endpoint_t *endpoint)
{
    const uint8_t payload[] = {
        UARTLINK_LINK_OP_ESTABLISH, 1u,
        UARTLINK_LINK_VERSION_1, UARTLINK_LINK_VERSION_1,
        64u, 0u,
    };
    feed_packet(endpoint, UARTLINK_SERVICE_LINK_MANAGEMENT,
                payload, sizeof(payload));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE, uartlink_get_state(endpoint));
    acknowledge_one_tx(endpoint);
}

static void init_endpoint(uartlink_link_endpoint_t *endpoint,
                          uartlink_service_state_t *state,
                          callback_fixture_t *callback)
{
    static const uartlink_service_descriptor_t service = {
        .handle = 1u,
        .major = 1u,
        .minor = 0u,
        .contract_id_len = 4u,
        .contract_id = { 't', 'e', 's', 't' },
    };
    const uartlink_target_config_t config = {
        .min_link_version = UARTLINK_LINK_VERSION_1,
        .max_link_version = UARTLINK_LINK_VERSION_1,
        .link_mtu = 64u,
        .catalog = &service,
        .service_states = state,
        .service_count = 1u,
    };

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_target_init(endpoint, &config));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_set_rx_callback(endpoint, 1u,
                                                receive_callback, callback));
    establish(endpoint);
}

static void test_release_callback_dispatches_borrowed_packet_and_reopens_credit(void)
{
    uartlink_link_endpoint_t endpoint;
    uartlink_service_state_t state;
    callback_fixture_t callback = { .action = UARTLINK_RX_RELEASE };
    init_endpoint(&endpoint, &state, &callback);

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_credit_update(&endpoint, 1u, 1u));
    acknowledge_one_tx(&endpoint);

    const uint8_t payload[] = { 0x12u, 0x34u };
    feed_packet(&endpoint, 1u, payload, sizeof(payload));

    TEST_ASSERT_EQ_INT(1u, callback.calls);
    TEST_ASSERT_EQ_INT(sizeof(payload), callback.payload_len);
    TEST_ASSERT_BYTES_EQ(payload, callback.payload, sizeof(payload));
    TEST_ASSERT_EQ_INT(1u,
                       uartlink_get_rx_advertised_credit(&endpoint, 1u));
    acknowledge_one_tx(&endpoint);
}

static void test_retain_callback_keeps_credit_closed_until_release(void)
{
    uartlink_link_endpoint_t endpoint;
    uartlink_service_state_t state;
    callback_fixture_t callback = { .action = UARTLINK_RX_RETAIN };
    init_endpoint(&endpoint, &state, &callback);

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_credit_update(&endpoint, 1u, 1u));
    acknowledge_one_tx(&endpoint);
    feed_packet(&endpoint, 1u, (const uint8_t[]){ 0xa5u }, 1u);

    TEST_ASSERT_EQ_INT(1u, callback.calls);
    TEST_ASSERT_EQ_INT(0u,
                       uartlink_get_rx_advertised_credit(&endpoint, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_release_rx_slot(&endpoint, 1u));
    TEST_ASSERT_EQ_INT(1u,
                       uartlink_get_rx_advertised_credit(&endpoint, 1u));
    acknowledge_one_tx(&endpoint);
}

static void test_release_defers_credit_update_while_management_queue_is_full(void)
{
    uartlink_link_endpoint_t endpoint;
    uartlink_service_state_t state;
    callback_fixture_t callback = { .action = UARTLINK_RX_RELEASE };
    init_endpoint(&endpoint, &state, &callback);

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_credit_update(&endpoint, 1u, 1u));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_credit_update(&endpoint, 1u, 1u));

    const uint8_t payload[] = { 0x5au };
    feed_packet(&endpoint, 1u, payload, sizeof(payload));

    TEST_ASSERT_EQ_INT(1u, callback.calls);
    TEST_ASSERT_EQ_INT(0u,
                       uartlink_get_rx_advertised_credit(&endpoint, 1u));

    acknowledge_one_tx(&endpoint);
    TEST_ASSERT_EQ_INT(1u,
                       uartlink_get_rx_advertised_credit(&endpoint, 1u));
    acknowledge_one_tx(&endpoint);
    acknowledge_one_tx(&endpoint);
}

static void test_packet_without_credit_faults_before_callback(void)
{
    uartlink_link_endpoint_t endpoint;
    uartlink_service_state_t state;
    callback_fixture_t callback = { .action = UARTLINK_RX_RELEASE };
    init_endpoint(&endpoint, &state, &callback);

    uint8_t packet[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t packet_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_encode_frame(1u,
                                             (const uint8_t[]){ 0xffu }, 1u,
                                             packet, sizeof(packet),
                                             &packet_len));
    int32_t result = UARTLINK_OK;
    for (size_t i = 0u; i < packet_len; i++) {
        result = uartlink_receive_byte(&endpoint, packet[i]);
    }

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_NO_CREDIT, result);
    TEST_ASSERT_EQ_INT(0u, callback.calls);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT, uartlink_get_state(&endpoint));
}

int main(void)
{
    test_release_callback_dispatches_borrowed_packet_and_reopens_credit();
    test_retain_callback_keeps_credit_closed_until_release();
    test_release_defers_credit_update_while_management_queue_is_full();
    test_packet_without_credit_faults_before_callback();
    return 0;
}

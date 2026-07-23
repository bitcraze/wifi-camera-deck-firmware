#include "test_support.h"
#include "controlservice.h"
#include "uartruntime_core.h"
#include "uartlink_initiator_fixture.h"
#include "value.h"

#include <string.h>

#define FAKE_TX_PACKETS 16u

typedef struct fake_transport_t {
    uint8_t packets[FAKE_TX_PACKETS][UARTLINK_FRAME_MAX_ENCODED_SIZE];
    uint16_t lengths[FAKE_TX_PACKETS];
    uint16_t count;
    bool try_busy;
} fake_transport_t;

static void fake_write_packet_wait(void *context,
                                   const uint8_t *packet,
                                   uint16_t length)
{
    fake_transport_t *transport = context;
    TEST_ASSERT_TRUE(transport->count < FAKE_TX_PACKETS);
    TEST_ASSERT_TRUE(length <= sizeof(transport->packets[0]));
    memcpy(transport->packets[transport->count], packet, length);
    transport->lengths[transport->count] = length;
    transport->count++;
}

static bool fake_write_packet_try(void *context,
                                  const uint8_t *packet,
                                  uint16_t length)
{
    fake_transport_t *transport = context;
    if (transport->try_busy) {
        return false;
    }
    fake_write_packet_wait(context, packet, length);
    return true;
}

static uartruntime_io_t fake_io(fake_transport_t *transport)
{
    return (uartruntime_io_t) {
        .write_packet_wait = fake_write_packet_wait,
        .write_packet_try = fake_write_packet_try,
        .context = transport,
    };
}

static void deliver_all(uartlink_initiator_fixture_t *fixture,
                        fake_transport_t *transport)
{
    for (uint16_t packet = 0u; packet < transport->count; packet++) {
        for (uint16_t byte = 0u; byte < transport->lengths[packet]; byte++) {
            TEST_ASSERT_EQ_INT(
                UARTLINK_OK,
                uartlink_initiator_fixture_receive_byte(
                    fixture, transport->packets[packet][byte]));
        }
    }
    memset(transport, 0, sizeof(*transport));
}

static void receive_frame(uartruntime_core_t *runtime,
                          const uint8_t *frame,
                          size_t frame_len)
{
    TEST_ASSERT_TRUE(frame_len <= UINT16_MAX);
    uartruntime_core_receive(runtime, frame, (uint16_t)frame_len);
}

static uint8_t establish_and_discover_control(
    uartlink_initiator_fixture_t *fixture,
    uartruntime_core_t *runtime,
    fake_transport_t *transport)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    uartlink_initiator_fixture_init(fixture);
    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_establish(
            fixture, frame, sizeof(frame), &frame_len));
    receive_frame(runtime, frame, frame_len);

    /* Establishment reply and initial Control credit are event-driven. */
    TEST_ASSERT_EQ_INT(2u, transport->count);
    deliver_all(fixture, transport);
    TEST_ASSERT_TRUE(fixture->active);

    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_get_service_count(
            fixture, frame, sizeof(frame), &frame_len));
    receive_frame(runtime, frame, frame_len);
    TEST_ASSERT_EQ_INT(1u, transport->count);
    deliver_all(fixture, transport);
    TEST_ASSERT_EQ_INT(1u, fixture->service_count);

    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_get_service_descriptor(
            fixture, 0u, frame, sizeof(frame), &frame_len));
    receive_frame(runtime, frame, frame_len);
    TEST_ASSERT_EQ_INT(1u, transport->count);
    deliver_all(fixture, transport);

    const uartlink_service_descriptor_t *control = &fixture->descriptors[0];
    static const uint8_t contract[] = "bitcraze.control";
    TEST_ASSERT_BYTES_EQ(contract, control->contract_id,
                         sizeof(contract) - 1u);
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(
        fixture, control->handle));
    TEST_ASSERT_EQ_INT(
        CONTROLSERVICE_RX_CREDIT,
        uartlink_initiator_fixture_get_tx_credit(fixture, control->handle));
    return control->handle;
}

static void test_init_requires_an_infallible_transport_sink(void)
{
    uartruntime_core_t runtime;
    const uartruntime_io_t missing_sink = {0};

    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartruntime_core_init(NULL, &missing_sink));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartruntime_core_init(&runtime, NULL));
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartruntime_core_init(&runtime, &missing_sink));
}

static void test_receive_is_event_driven_and_opens_control_credit(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t control = establish_and_discover_control(
        &fixture, &runtime, &transport);

    TEST_ASSERT_TRUE(control != 0u);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_RX_CREDIT,
                       uartruntime_core_get_control_rx_advertised_credit(
                           &runtime));
    TEST_ASSERT_EQ_INT(1u,
                       uartruntime_core_get_control_credit_open_attempts(
                           &runtime));
    TEST_ASSERT_EQ_INT(1u,
                       uartruntime_core_get_control_credit_open_successes(
                           &runtime));
    TEST_ASSERT_TRUE(uartruntime_core_get_rx_bytes(&runtime) > 0u);
    TEST_ASSERT_TRUE(uartruntime_core_get_tx_bytes(&runtime) > 0u);
}

static void test_control_callback_response_and_credit_replenishment(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t control = establish_and_discover_control(
        &fixture, &runtime, &transport);

    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_credit_update(
            &fixture, control, 1u, frame, sizeof(frame), &frame_len));
    receive_frame(&runtime, frame, frame_len);
    TEST_ASSERT_EQ_INT(0u, transport.count);

    const uint8_t request[] = {
        CONTROLSERVICE_OP_GET, 0x2a, 0x13,
        'm','e','t','a','.','s','c','h','e','m','a','_','m','o','d','u','l','e','s',
    };
    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_normal_frame(
            &fixture, control, request, sizeof(request),
            frame, sizeof(frame), &frame_len));
    receive_frame(&runtime, frame, frame_len);

    /* The response and absolute credit update are queued without polling. */
    TEST_ASSERT_EQ_INT(2u, transport.count);
    deliver_all(&fixture, &transport);

    uint8_t service = 0u;
    uint8_t response[8];
    uint16_t response_len = 0u;
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_take_rx(
        &fixture, &service, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(control, service);
    TEST_ASSERT_BYTES_EQ(
        ((const uint8_t[]){
            CONTROLSERVICE_OP_VALUE, 0x2a,
            CONTROLSERVICE_VALUE_TYPE_BYTES, 0x01, 0x00,
        }),
        response,
        response_len);
    TEST_ASSERT_EQ_INT(
        CONTROLSERVICE_RX_CREDIT,
        uartlink_initiator_fixture_get_tx_credit(&fixture, control));
}

static void grant_target_tx_credit(uartlink_initiator_fixture_t *fixture,
                                   uartruntime_core_t *runtime,
                                   uint8_t service,
                                   uint8_t credit)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_credit_update(
            fixture, service, credit, frame, sizeof(frame), &frame_len));
    receive_frame(runtime, frame, frame_len);
}

static void test_blocking_send_has_only_credit_or_acceptance_outcomes(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t control = establish_and_discover_control(
        &fixture, &runtime, &transport);

    const uint8_t payload[] = { 0x41u, 0x42u };
    TEST_ASSERT_EQ_INT(
        UARTRUNTIME_CORE_TX_NO_CREDIT,
        uartruntime_core_send_wait(
            &runtime, control, payload, sizeof(payload)));
    TEST_ASSERT_EQ_INT(0u, transport.count);

    grant_target_tx_credit(&fixture, &runtime, control, 1u);
    TEST_ASSERT_EQ_INT(
        UARTRUNTIME_CORE_TX_ACCEPTED,
        uartruntime_core_send_wait(
            &runtime, control, payload, sizeof(payload)));
    TEST_ASSERT_EQ_INT(1u, transport.count);
    TEST_ASSERT_EQ_INT(0u,
                       uartlink_get_tx_credit(&runtime.endpoint, control));
}

static void test_try_send_busy_does_not_consume_credit_or_accept_packet(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t control = establish_and_discover_control(
        &fixture, &runtime, &transport);
    grant_target_tx_credit(&fixture, &runtime, control, 1u);

    const uint8_t payload[] = { 0x55u };
    const uint16_t frames_before_busy =
        uartlink_get_counters(&runtime.endpoint)->tx_frames;
    transport.try_busy = true;
    TEST_ASSERT_EQ_INT(
        UARTRUNTIME_CORE_TX_BUSY,
        uartruntime_core_send_try(
            &runtime, control, payload, sizeof(payload)));
    TEST_ASSERT_EQ_INT(0u, transport.count);
    TEST_ASSERT_EQ_INT(1u,
                       uartlink_get_tx_credit(&runtime.endpoint, control));
    TEST_ASSERT_EQ_INT(
        frames_before_busy,
        uartlink_get_counters(&runtime.endpoint)->tx_frames);

    transport.try_busy = false;
    TEST_ASSERT_EQ_INT(
        UARTRUNTIME_CORE_TX_ACCEPTED,
        uartruntime_core_send_try(
            &runtime, control, payload, sizeof(payload)));
    TEST_ASSERT_EQ_INT(1u, transport.count);
    TEST_ASSERT_EQ_INT(0u,
                       uartlink_get_tx_credit(&runtime.endpoint, control));
}

static void test_unexpected_wait_send_error_is_an_invariant_fault(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    uint8_t payload[UARTRUNTIME_MAX_PAYLOAD_BYTES + 1u] = {0};

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t control = establish_and_discover_control(
        &fixture, &runtime, &transport);
    grant_target_tx_credit(&fixture, &runtime, control, 1u);

    TEST_ASSERT_EQ_INT(
        UARTRUNTIME_CORE_TX_INVARIANT_FAULT,
        uartruntime_core_send_wait(
            &runtime, control, payload, sizeof(payload)));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));
}

static void test_unexpected_try_send_error_is_an_invariant_fault(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    uint8_t payload[UARTRUNTIME_MAX_PAYLOAD_BYTES + 1u] = {0};

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t control = establish_and_discover_control(
        &fixture, &runtime, &transport);
    grant_target_tx_credit(&fixture, &runtime, control, 1u);

    TEST_ASSERT_EQ_INT(
        UARTRUNTIME_CORE_TX_INVARIANT_FAULT,
        uartruntime_core_send_try(
            &runtime, control, payload, sizeof(payload)));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));
}

static void test_active_rx_overflow_faults_link(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    (void)establish_and_discover_control(&fixture, &runtime, &transport);
    uartruntime_core_note_rx_overflow(&runtime);

    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_rx_overflows(&runtime));
}

static void test_inactive_rx_overflow_does_not_poison_new_session(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uartruntime_core_note_rx_overflow(&runtime);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE,
                       uartruntime_core_get_state(&runtime));

    (void)establish_and_discover_control(&fixture, &runtime, &transport);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_rx_overflows(&runtime));
}

int main(void)
{
    test_init_requires_an_infallible_transport_sink();
    test_receive_is_event_driven_and_opens_control_credit();
    test_control_callback_response_and_credit_replenishment();
    test_blocking_send_has_only_credit_or_acceptance_outcomes();
    test_try_send_busy_does_not_consume_credit_or_accept_packet();
    test_unexpected_wait_send_error_is_an_invariant_fault();
    test_unexpected_try_send_error_is_an_invariant_fault();
    test_active_rx_overflow_faults_link();
    test_inactive_rx_overflow_does_not_poison_new_session();
    return 0;
}

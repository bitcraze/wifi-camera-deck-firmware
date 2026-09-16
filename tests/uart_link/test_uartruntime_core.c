#include "test_support.h"
#include "controlservice.h"
#include "uartruntime_core.h"
#include "uartlink_initiator_fixture.h"
#include "value.h"
#include "uartlink_frame.h"
#include "uartlink_management.h"

#include <string.h>

#define FAKE_TX_PACKETS 16u

typedef struct fake_transport_t {
    uint8_t packets[FAKE_TX_PACKETS][UARTLINK_FRAME_MAX_ENCODED_SIZE];
    uint16_t lengths[FAKE_TX_PACKETS];
    uint16_t count;
    bool try_busy;
} fake_transport_t;

static void fake_accept_packet(fake_transport_t *transport,
                               const uint8_t *packet,
                               uint16_t length)
{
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
    fake_accept_packet(transport, packet, length);
    return true;
}

static uartruntime_io_t fake_io(fake_transport_t *transport)
{
    return (uartruntime_io_t) {
        .write_packet_try = fake_write_packet_try,
        .context = transport,
    };
}

static void deliver_packet(uartlink_initiator_fixture_t *fixture,
                           fake_transport_t *transport,
                           uint16_t packet)
{
    for (uint16_t byte = 0u; byte < transport->lengths[packet]; byte++) {
        TEST_ASSERT_EQ_INT(UARTLINK_OK,
            uartlink_initiator_fixture_receive_byte(
                fixture, transport->packets[packet][byte]));
    }
}

static void deliver_all(uartlink_initiator_fixture_t *fixture,
                        fake_transport_t *transport)
{
    for (uint16_t packet = 0u; packet < transport->count; packet++) {
        deliver_packet(fixture, transport, packet);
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
    TEST_ASSERT_EQ_INT(2u, fixture->service_count);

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

static void test_init_requires_a_nonblocking_transport_sink(void)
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

static void test_receive_defers_tx_while_transport_is_busy(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = { .try_busy = true };
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uartlink_initiator_fixture_init(&fixture);
    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_establish(
            &fixture, frame, sizeof(frame), &frame_len));

    receive_frame(&runtime, frame, frame_len);
    TEST_ASSERT_EQ_INT(0u, transport.count);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&runtime));

    transport.try_busy = false;
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(2u, transport.count);
    deliver_all(&fixture, &transport);
    TEST_ASSERT_TRUE(fixture.active);
}

static uint8_t discover_console(uartlink_initiator_fixture_t *fixture,
                                uartruntime_core_t *runtime,
                                fake_transport_t *transport)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartlink_initiator_fixture_make_get_service_descriptor(
            fixture, 1u, frame, sizeof(frame), &frame_len));
    receive_frame(runtime, frame, frame_len);
    deliver_all(fixture, transport);
    const uartlink_service_descriptor_t *console = &fixture->descriptors[1];
    TEST_ASSERT_EQ_INT(CONSOLESERVICE_CONTRACT_ID_LEN, console->contract_id_len);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)CONSOLESERVICE_CONTRACT_ID,
                         console->contract_id, console->contract_id_len);
    TEST_ASSERT_EQ_INT(CONSOLESERVICE_VERSION_MAJOR, console->major);
    TEST_ASSERT_EQ_INT(CONSOLESERVICE_VERSION_MINOR, console->minor);
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(fixture, console->handle));
    return console->handle;
}

static void test_control_callback_response_and_credit_replenishment(bool with_console)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    uint8_t storage[32];
    consoleservice_spool_t spool;
    consoleservice_init_spool(&spool, storage, sizeof(storage));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartruntime_core_init_with_console(&runtime, &io,
                                           with_console ? &spool : NULL));
    const uint8_t control = establish_and_discover_control(
        &fixture, &runtime, &transport);

    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_credit_update(
            &fixture, control, 1u, frame, sizeof(frame), &frame_len));
    receive_frame(&runtime, frame, frame_len);
    TEST_ASSERT_EQ_INT(0u, transport.count);

    uint8_t console = 0u;
    if (with_console) {
        console = discover_console(&fixture, &runtime, &transport);
        consoleservice_write_spool(&spool, (const uint8_t *)"log", 3u);
        transport.try_busy = true;
        TEST_ASSERT_EQ_INT(UARTLINK_OK,
            uartlink_initiator_fixture_make_credit_update(
                &fixture, console, 1u, frame, sizeof(frame), &frame_len));
        receive_frame(&runtime, frame, frame_len);
    }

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
    if (with_console) {
        TEST_ASSERT_EQ_INT(0u, transport.count);
        transport.try_busy = false;
        uartruntime_core_process(&runtime);
    }
    TEST_ASSERT_EQ_INT(with_console ? 3u : 2u, transport.count);
    uint8_t service = 0u;
    uint8_t response[8];
    uint16_t response_len = 0u;
    if (with_console) {
        /* Consume the older Console packet before the fixture's single RX slot
         * is needed for Control. Both were admitted without waiting on UART. */
        deliver_packet(&fixture, &transport, 0u);
        TEST_ASSERT_TRUE(uartlink_initiator_fixture_take_rx(
            &fixture, &service, response, sizeof(response), &response_len));
        TEST_ASSERT_EQ_INT(console, service);
        TEST_ASSERT_EQ_INT(3u, response_len);
        TEST_ASSERT_BYTES_EQ((const uint8_t *)"log", response, response_len);
        TEST_ASSERT_EQ_INT(0u, consoleservice_get_spool_pending_size(&spool));
        for (uint16_t packet = 1u; packet < transport.count; packet++) {
            deliver_packet(&fixture, &transport, packet);
        }
    } else {
        deliver_all(&fixture, &transport);
    }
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

static void expect_console(uartlink_initiator_fixture_t *fixture,
                            fake_transport_t *transport,
                            uint8_t console,
                            const char *expected)
{
    uint8_t payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint8_t service = 0u;
    uint16_t length = 0u;
    deliver_all(fixture, transport);
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_take_rx(
        fixture, &service, payload, sizeof(payload), &length));
    TEST_ASSERT_EQ_INT(console, service);
    TEST_ASSERT_EQ_INT(strlen(expected), length);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)expected, payload, length);
}

static void test_console_retains_without_credit_and_retries_busy_queue(void)
{
    uint8_t storage[32];
    consoleservice_spool_t spool;
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    consoleservice_init_spool(&spool, storage, sizeof(storage));
    consoleservice_write_spool(&spool, (const uint8_t *)"hello", 5u);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartruntime_core_init_with_console(&runtime, &io, &spool));
    (void)establish_and_discover_control(&fixture, &runtime, &transport);
    const uint8_t console = discover_console(&fixture, &runtime, &transport);
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(5u, consoleservice_get_spool_pending_size(&spool));
    TEST_ASSERT_EQ_INT(0u, transport.count);

    transport.try_busy = true;
    grant_target_tx_credit(&fixture, &runtime, console, 1u);
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(5u, consoleservice_get_spool_pending_size(&spool));
    TEST_ASSERT_EQ_INT(0u, transport.count);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE, uartruntime_core_get_state(&runtime));
    transport.try_busy = false;
    uartruntime_core_process(&runtime);
    /* Commit on queue acceptance, before delivery to the remote fixture. */
    TEST_ASSERT_EQ_INT(0u, consoleservice_get_spool_pending_size(&spool));
    expect_console(&fixture, &transport, console, "hello");

    consoleservice_write_spool(&spool, (const uint8_t *)"later", 5u);
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(5u, consoleservice_get_spool_pending_size(&spool));
    grant_target_tx_credit(&fixture, &runtime, console, 1u);
    expect_console(&fixture, &transport, console, "later");
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(0u, transport.count);
}

static void test_console_overwrite_while_queue_is_busy_preserves_new_bytes(void)
{
    uint8_t storage[8];
    consoleservice_spool_t spool;
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    consoleservice_init_spool(&spool, storage, sizeof(storage));
    consoleservice_write_spool(&spool, (const uint8_t *)"abcdefgh", 8u);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartruntime_core_init_with_console(&runtime, &io, &spool));
    (void)establish_and_discover_control(&fixture, &runtime, &transport);
    const uint8_t console = discover_console(&fixture, &runtime, &transport);
    transport.try_busy = true;
    grant_target_tx_credit(&fixture, &runtime, console, 1u);
    consoleservice_write_spool(&spool, (const uint8_t *)"ijkl", 4u);
    transport.try_busy = false;
    uartruntime_core_process(&runtime);
    expect_console(&fixture, &transport, console, "abcdefgh");
    TEST_ASSERT_EQ_INT(4u, consoleservice_get_spool_pending_size(&spool));
    TEST_ASSERT_EQ_INT(4u, consoleservice_get_spool_lost_bytes(&spool));
    grant_target_tx_credit(&fixture, &runtime, console, 1u);
    expect_console(&fixture, &transport, console, "\r\n[console data lost]\r\n");
    grant_target_tx_credit(&fixture, &runtime, console, 1u);
    expect_console(&fixture, &transport, console, "ijkl");
    TEST_ASSERT_EQ_INT(0u, consoleservice_get_spool_pending_size(&spool));
}

static void test_console_session_reset_retains_only_unaccepted_data(void)
{
    uint8_t storage[32];
    consoleservice_spool_t spool;
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    consoleservice_init_spool(&spool, storage, sizeof(storage));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartruntime_core_init_with_console(&runtime, &io, &spool));
    (void)establish_and_discover_control(&fixture, &runtime, &transport);
    uint8_t console = discover_console(&fixture, &runtime, &transport);
    consoleservice_write_spool(&spool, (const uint8_t *)"old", 3u);
    grant_target_tx_credit(&fixture, &runtime, console, 1u);
    expect_console(&fixture, &transport, console, "old");
    consoleservice_write_spool(&spool, (const uint8_t *)"retained", 8u);
    transport.try_busy = true;
    grant_target_tx_credit(&fixture, &runtime, console, 1u);
    TEST_ASSERT_EQ_INT(8u, consoleservice_get_spool_pending_size(&spool));
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_initiator_fixture_init(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartlink_initiator_fixture_make_establish(
            &fixture, frame, sizeof(frame), &frame_len));
    receive_frame(&runtime, frame, frame_len);
    transport.try_busy = false;
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(2u, transport.count);
    deliver_all(&fixture, &transport);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartlink_initiator_fixture_make_get_service_count(
            &fixture, frame, sizeof(frame), &frame_len));
    receive_frame(&runtime, frame, frame_len);
    deliver_all(&fixture, &transport);
    console = discover_console(&fixture, &runtime, &transport);
    grant_target_tx_credit(&fixture, &runtime, console, 1u);
    expect_console(&fixture, &transport, console, "retained");
}

static void test_console_event_work_is_bounded(void)
{
    uint8_t storage[512];
    uint8_t bytes[512] = {0};
    consoleservice_spool_t spool;
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    consoleservice_init_spool(&spool, storage, sizeof(storage));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartruntime_core_init_with_console(&runtime, &io, &spool));
    (void)establish_and_discover_control(&fixture, &runtime, &transport);
    const uint8_t console = discover_console(&fixture, &runtime, &transport);
    /* The fixture models one RX slot; encode a larger receiver window here. */
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    const uint8_t credit[] = { UARTLINK_LINK_OP_CREDIT_UPDATE, 0u, console, 8u };
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartlink_encode_frame(UARTLINK_SERVICE_LINK_MANAGEMENT,
            credit, sizeof(credit), frame, sizeof(frame), &frame_len));
    receive_frame(&runtime, frame, frame_len);
    consoleservice_write_spool(&spool, bytes, sizeof(bytes));
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(4u, transport.count);
    TEST_ASSERT_EQ_INT(256u, consoleservice_get_spool_pending_size(&spool));
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(8u, transport.count);
    TEST_ASSERT_EQ_INT(0u, consoleservice_get_spool_pending_size(&spool));
}

int main(void)
{
    test_console_retains_without_credit_and_retries_busy_queue();
    test_console_overwrite_while_queue_is_busy_preserves_new_bytes();
    test_console_session_reset_retains_only_unaccepted_data();
    test_console_event_work_is_bounded();
    test_init_requires_a_nonblocking_transport_sink();
    test_receive_is_event_driven_and_opens_control_credit();
    test_receive_defers_tx_while_transport_is_busy();
    test_control_callback_response_and_credit_replenishment(false);
    test_control_callback_response_and_credit_replenishment(true);
    test_try_send_busy_does_not_consume_credit_or_accept_packet();
    test_unexpected_try_send_error_is_an_invariant_fault();
    test_active_rx_overflow_faults_link();
    test_inactive_rx_overflow_does_not_poison_new_session();
    return 0;
}

#include "test_support.h"
#include "golden_vectors.h"
#include "apiservice_mock.h"
#include "runtime_sim.h"
#include "apiservice.h"
#include "uartruntime_core.h"
#include "uartlink_initiator_fixture.h"
#include "apiservice_value.h"
#include "uartlink_frame.h"
#include "uartlink_management.h"

#include <string.h>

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

static void test_receive_is_event_driven_and_opens_apiservice_credit(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t apiservice = establish_and_discover_apiservice(
        &fixture, &runtime, &transport);

    TEST_ASSERT_TRUE(apiservice != 0u);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(APISERVICE_RX_CREDIT,
                       uartruntime_core_get_apiservice_rx_advertised_credit(
                           &runtime));
    TEST_ASSERT_EQ_INT(1u,
                       uartruntime_core_get_apiservice_credit_open_attempts(
                           &runtime));
    TEST_ASSERT_EQ_INT(1u,
                       uartruntime_core_get_apiservice_credit_open_successes(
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

static void test_try_send_busy_does_not_consume_credit_or_accept_packet(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t apiservice = establish_and_discover_apiservice(
        &fixture, &runtime, &transport);
    grant_target_tx_credit(&fixture, &runtime, apiservice, 1u);

    const uint8_t payload[] = { 0x55u };
    const uint16_t frames_before_busy =
        uartlink_get_counters(&runtime.endpoint)->tx_frames;
    transport.try_busy = true;
    TEST_ASSERT_EQ_INT(
        UARTRUNTIME_CORE_TX_BUSY,
        uartruntime_core_send_try(
            &runtime, apiservice, payload, sizeof(payload)));
    TEST_ASSERT_EQ_INT(0u, transport.count);
    TEST_ASSERT_EQ_INT(1u,
                       uartlink_get_tx_credit(&runtime.endpoint, apiservice));
    TEST_ASSERT_EQ_INT(
        frames_before_busy,
        uartlink_get_counters(&runtime.endpoint)->tx_frames);

    transport.try_busy = false;
    TEST_ASSERT_EQ_INT(
        UARTRUNTIME_CORE_TX_ACCEPTED,
        uartruntime_core_send_try(
            &runtime, apiservice, payload, sizeof(payload)));
    TEST_ASSERT_EQ_INT(1u, transport.count);
    TEST_ASSERT_EQ_INT(0u,
                       uartlink_get_tx_credit(&runtime.endpoint, apiservice));
}

static void test_unexpected_try_send_error_is_an_invariant_fault(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    uint8_t payload[UARTRUNTIME_MAX_PAYLOAD_BYTES + 1u] = {0};

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t apiservice = establish_and_discover_apiservice(
        &fixture, &runtime, &transport);
    grant_target_tx_credit(&fixture, &runtime, apiservice, 1u);

    TEST_ASSERT_EQ_INT(
        UARTRUNTIME_CORE_TX_INVARIANT_FAULT,
        uartruntime_core_send_try(
            &runtime, apiservice, payload, sizeof(payload)));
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
    (void)establish_and_discover_apiservice(&fixture, &runtime, &transport);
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

    (void)establish_and_discover_apiservice(&fixture, &runtime, &transport);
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

static void test_console_waits_for_credit_and_retries_busy_queue(void)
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
    (void)establish_and_discover_apiservice(&fixture, &runtime, &transport);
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
    (void)establish_and_discover_apiservice(&fixture, &runtime, &transport);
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

static void test_console_session_reset_resends_only_unaccepted_data(void)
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
    (void)establish_and_discover_apiservice(&fixture, &runtime, &transport);
    uint8_t console = discover_console(&fixture, &runtime, &transport);
    consoleservice_write_spool(&spool, (const uint8_t *)"old", 3u);
    grant_target_tx_credit(&fixture, &runtime, console, 1u);
    expect_console(&fixture, &transport, console, "old");
    consoleservice_write_spool(&spool, (const uint8_t *)"buffered", 8u);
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
    expect_console(&fixture, &transport, console, "buffered");
}

static void test_console_event_work_is_bounded(void)
{
    /* Eight full console frames. */
    uint8_t storage[1024];
    uint8_t bytes[8u * UARTRUNTIME_MAX_PAYLOAD_BYTES] = {0};
    consoleservice_spool_t spool;
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    consoleservice_init_spool(&spool, storage, sizeof(storage));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartruntime_core_init_with_console(&runtime, &io, &spool));
    (void)establish_and_discover_apiservice(&fixture, &runtime, &transport);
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
    TEST_ASSERT_EQ_INT(4u * UARTRUNTIME_MAX_PAYLOAD_BYTES,
                       consoleservice_get_spool_pending_size(&spool));
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(8u, transport.count);
    TEST_ASSERT_EQ_INT(0u, consoleservice_get_spool_pending_size(&spool));
}

/* API Service requests. The API Service is a mock: the test decides when the
 * response arrives and what it contains. */

static const uint8_t k_apiservice_request[] = {
    APISERVICE_OP_GET, 0x2a, 0x13,
    'm','e','t','a','.','c','o','n','t','r','a','c','t','_','c','o','u','n','t',
};
static const uint8_t k_apiservice_response[] = {
    APISERVICE_OP_VALUE, 0x2a, APISERVICE_VALUE_TYPE_U8, 0x01, 0x00,
};

static void send_apiservice_request(uartlink_initiator_fixture_t *fixture,
                                 uartruntime_core_t *runtime,
                                 uint8_t apiservice)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_normal_frame(
            fixture, apiservice, k_apiservice_request, sizeof(k_apiservice_request),
            frame, sizeof(frame), &frame_len));
    receive_frame(runtime, frame, frame_len);
}

static void expect_apiservice_response(uartlink_initiator_fixture_t *fixture,
                                    uint8_t apiservice)
{
    uint8_t service = 0u;
    uint8_t response[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t response_len = 0u;

    TEST_ASSERT_TRUE(uartlink_initiator_fixture_take_rx(
        fixture, &service, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(apiservice, service);
    TEST_ASSERT_EQ_INT(sizeof(k_apiservice_response), response_len);
    TEST_ASSERT_BYTES_EQ(k_apiservice_response, response, response_len);
}

/* Establish the Link, bind the API Service and give the deck credit for one
 * response. */
static uint8_t start_apiservice(uartlink_initiator_fixture_t *fixture,
                             uartruntime_core_t *runtime,
                             fake_transport_t *transport)
{
    apiservice_mock_reset();
    const uint8_t apiservice = establish_and_discover_apiservice(
        fixture, runtime, transport);
    grant_target_tx_credit(fixture, runtime, apiservice, 1u);
    TEST_ASSERT_EQ_INT(0u, transport->count);
    return apiservice;
}

static void test_apiservice_request_is_handed_over_and_rx_slot_retained(
    bool with_console)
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
    const uint8_t apiservice = start_apiservice(&fixture, &runtime, &transport);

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

    send_apiservice_request(&fixture, &runtime, apiservice);

    /* The request is passed on, with the negotiated payload as the capacity
     * of the response. */
    TEST_ASSERT_EQ_INT(1u, g_apiservice_mock.submit_calls);
    TEST_ASSERT_EQ_INT(sizeof(k_apiservice_request),
                       g_apiservice_mock.request_len);
    TEST_ASSERT_BYTES_EQ(k_apiservice_request, g_apiservice_mock.request,
                         sizeof(k_apiservice_request));
    TEST_ASSERT_EQ_INT(UARTRUNTIME_MAX_PAYLOAD_BYTES, g_apiservice_mock.response_capacity);

    /* Until the response arrives, nothing is sent and the RX slot is kept. */
    transport.try_busy = false;
    uartruntime_core_process(&runtime);
    if (with_console) {
        /* Only the Console output. */
        TEST_ASSERT_EQ_INT(1u, transport.count);
        expect_console(&fixture, &transport, console, "log");
        TEST_ASSERT_EQ_INT(0u, consoleservice_get_spool_pending_size(&spool));
    }
    TEST_ASSERT_EQ_INT(0u, transport.count);
    TEST_ASSERT_EQ_INT(0u,
                       uartruntime_core_get_apiservice_rx_advertised_credit(
                           &runtime));

    /* The response and the credit update, after the TX ack of the
     * response. */
    uartruntime_core_submit_apiservice_response(&runtime, k_apiservice_response,
                                             sizeof(k_apiservice_response));
    TEST_ASSERT_EQ_INT(0u, transport.count);
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(2u, transport.count);
    deliver_all(&fixture, &transport);
    expect_apiservice_response(&fixture, apiservice);
    TEST_ASSERT_EQ_INT(
        APISERVICE_RX_CREDIT,
        uartlink_initiator_fixture_get_tx_credit(&fixture, apiservice));
    TEST_ASSERT_EQ_INT(1u, g_apiservice_mock.submit_calls);
}

static void test_apiservice_response_waits_for_the_transport(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t apiservice = start_apiservice(&fixture, &runtime, &transport);
    send_apiservice_request(&fixture, &runtime, apiservice);

    /* The response is pending while the transport is busy, and the credit is
     * not given back before the TX ack of the response. */
    transport.try_busy = true;
    uartruntime_core_submit_apiservice_response(&runtime, k_apiservice_response,
                                             sizeof(k_apiservice_response));
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(0u, transport.count);
    TEST_ASSERT_EQ_INT(0u,
                       uartruntime_core_get_apiservice_rx_advertised_credit(
                           &runtime));

    transport.try_busy = false;
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(2u, transport.count);
    deliver_all(&fixture, &transport);
    expect_apiservice_response(&fixture, apiservice);
    TEST_ASSERT_EQ_INT(
        APISERVICE_RX_CREDIT,
        uartlink_initiator_fixture_get_tx_credit(&fixture, apiservice));

    /* The next request is passed on. */
    grant_target_tx_credit(&fixture, &runtime, apiservice, 1u);
    send_apiservice_request(&fixture, &runtime, apiservice);
    TEST_ASSERT_EQ_INT(2u, g_apiservice_mock.submit_calls);
}

static void test_apiservice_empty_response_only_releases_the_rx_slot(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    uint8_t service = 0u;
    uint8_t response[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t response_len = 0u;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t apiservice = start_apiservice(&fixture, &runtime, &transport);
    send_apiservice_request(&fixture, &runtime, apiservice);

    uartruntime_core_submit_apiservice_response(&runtime, NULL, 0u);
    uartruntime_core_process(&runtime);
    /* Only the credit update. */
    TEST_ASSERT_EQ_INT(1u, transport.count);
    deliver_all(&fixture, &transport);
    TEST_ASSERT_TRUE(!uartlink_initiator_fixture_take_rx(
        &fixture, &service, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(
        APISERVICE_RX_CREDIT,
        uartlink_initiator_fixture_get_tx_credit(&fixture, apiservice));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&runtime));
}

static void test_apiservice_link_established_again_during_a_request(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uint8_t service = 0u;
    uint8_t response[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t response_len = 0u;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uint8_t apiservice = start_apiservice(&fixture, &runtime, &transport);
    send_apiservice_request(&fixture, &runtime, apiservice);
    TEST_ASSERT_EQ_INT(1u, g_apiservice_mock.submit_calls);

    /* The Initiator establishes the Link again. The deck answers, but does
     * not open API Service credit while the old request is in progress. */
    uartlink_initiator_fixture_init(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartlink_initiator_fixture_make_establish(
            &fixture, frame, sizeof(frame), &frame_len));
    receive_frame(&runtime, frame, frame_len);
    TEST_ASSERT_EQ_INT(1u, transport.count);
    deliver_all(&fixture, &transport);
    TEST_ASSERT_TRUE(fixture.active);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartlink_initiator_fixture_make_get_service_count(
            &fixture, frame, sizeof(frame), &frame_len));
    receive_frame(&runtime, frame, frame_len);
    deliver_all(&fixture, &transport);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
        uartlink_initiator_fixture_make_get_service_descriptor(
            &fixture, 0u, frame, sizeof(frame), &frame_len));
    receive_frame(&runtime, frame, frame_len);
    deliver_all(&fixture, &transport);
    apiservice = fixture.descriptors[0].handle;
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(&fixture, apiservice));
    grant_target_tx_credit(&fixture, &runtime, apiservice, 1u);
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(0u, transport.count);
    TEST_ASSERT_EQ_INT(0u,
                       uartruntime_core_get_apiservice_rx_advertised_credit(
                           &runtime));
    TEST_ASSERT_EQ_INT(0u,
                       uartlink_initiator_fixture_get_tx_credit(&fixture, apiservice));

    /* The response of the old request is dropped, and API Service credit is
     * opened in the new session. */
    uartruntime_core_submit_apiservice_response(&runtime, k_apiservice_response,
                                             sizeof(k_apiservice_response));
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(1u, transport.count);
    deliver_all(&fixture, &transport);
    TEST_ASSERT_TRUE(!uartlink_initiator_fixture_take_rx(
        &fixture, &service, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(
        APISERVICE_RX_CREDIT,
        uartlink_initiator_fixture_get_tx_credit(&fixture, apiservice));
    TEST_ASSERT_EQ_INT(1u, g_apiservice_mock.submit_calls);

    /* A request in the new session is answered. */
    send_apiservice_request(&fixture, &runtime, apiservice);
    TEST_ASSERT_EQ_INT(2u, g_apiservice_mock.submit_calls);
    uartruntime_core_submit_apiservice_response(&runtime, k_apiservice_response,
                                             sizeof(k_apiservice_response));
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(2u, transport.count);
    deliver_all(&fixture, &transport);
    expect_apiservice_response(&fixture, apiservice);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&runtime));
}

static void test_apiservice_refused_request_faults_the_link(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t apiservice = start_apiservice(&fixture, &runtime, &transport);
    g_apiservice_mock.refuse = true;
    send_apiservice_request(&fixture, &runtime, apiservice);
    TEST_ASSERT_EQ_INT(1u, g_apiservice_mock.submit_calls);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));
}

static void test_apiservice_response_without_request_faults_the_link(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    (void)start_apiservice(&fixture, &runtime, &transport);
    uartruntime_core_submit_apiservice_response(&runtime, k_apiservice_response,
                                             sizeof(k_apiservice_response));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));
}

/* NOTIFY messages from the API Service. */

static const uint8_t k_apiservice_notify[] = {
    APISERVICE_OP_NOTIFY, 0x05, 's', 't', 'a', 't', 'e',
    APISERVICE_VALUE_TYPE_U8, 0x01, 0x07,
};

static void expect_apiservice_payload(uartlink_initiator_fixture_t *fixture,
                                   uint8_t apiservice,
                                   const uint8_t *expected,
                                   uint16_t expected_len)
{
    uint8_t service = 0u;
    uint8_t payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t payload_len = 0u;

    TEST_ASSERT_TRUE(uartlink_initiator_fixture_take_rx(
        fixture, &service, payload, sizeof(payload), &payload_len));
    TEST_ASSERT_EQ_INT(apiservice, service);
    TEST_ASSERT_EQ_INT(expected_len, payload_len);
    TEST_ASSERT_BYTES_EQ(expected, payload, payload_len);
}

static void test_apiservice_notify_is_sent_with_credit_and_one_at_a_time(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t apiservice = start_apiservice(&fixture, &runtime, &transport);

    /* One message is held at a time. */
    TEST_ASSERT_TRUE(uartruntime_core_submit_apiservice_notify(
        &runtime, k_apiservice_notify, sizeof(k_apiservice_notify)));
    TEST_ASSERT_TRUE(!uartruntime_core_submit_apiservice_notify(
        &runtime, k_apiservice_notify, sizeof(k_apiservice_notify)));
    TEST_ASSERT_EQ_INT(0u, g_apiservice_mock.notify_ready_calls);

    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(1u, transport.count);
    /* Handed to the transport: the API Service may build the next one. */
    TEST_ASSERT_EQ_INT(1u, g_apiservice_mock.notify_ready_calls);
    deliver_all(&fixture, &transport);
    expect_apiservice_payload(&fixture, apiservice, k_apiservice_notify,
                           sizeof(k_apiservice_notify));
    /* A NOTIFY does not release the RX slot of a request. */
    TEST_ASSERT_EQ_INT(0u, g_apiservice_mock.submit_calls);

    /* The credit was used: the next one waits for new credit. */
    TEST_ASSERT_TRUE(uartruntime_core_submit_apiservice_notify(
        &runtime, k_apiservice_notify, sizeof(k_apiservice_notify)));
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(0u, transport.count);
    grant_target_tx_credit(&fixture, &runtime, apiservice, 1u);
    TEST_ASSERT_EQ_INT(1u, transport.count);
    deliver_all(&fixture, &transport);
    expect_apiservice_payload(&fixture, apiservice, k_apiservice_notify,
                           sizeof(k_apiservice_notify));
    TEST_ASSERT_EQ_INT(2u, g_apiservice_mock.notify_ready_calls);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&runtime));
}

static void test_apiservice_notify_waits_until_no_response_is_owed(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t apiservice = start_apiservice(&fixture, &runtime, &transport);
    send_apiservice_request(&fixture, &runtime, apiservice);

    /* A request is in progress: the NOTIFY does not take its credit. */
    TEST_ASSERT_TRUE(uartruntime_core_submit_apiservice_notify(
        &runtime, k_apiservice_notify, sizeof(k_apiservice_notify)));
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(0u, transport.count);

    /* The response goes first, with the credit update. */
    uartruntime_core_submit_apiservice_response(&runtime, k_apiservice_response,
                                             sizeof(k_apiservice_response));
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(2u, transport.count);
    deliver_all(&fixture, &transport);
    expect_apiservice_response(&fixture, apiservice);

    /* Then the NOTIFY, when the Crazyflie gives credit again. */
    grant_target_tx_credit(&fixture, &runtime, apiservice, 1u);
    TEST_ASSERT_EQ_INT(1u, transport.count);
    deliver_all(&fixture, &transport);
    expect_apiservice_payload(&fixture, apiservice, k_apiservice_notify,
                           sizeof(k_apiservice_notify));
}

static void test_apiservice_notify_larger_than_the_payload_is_dropped(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uint8_t too_large[UARTLINK_NORMAL_MAX_PAYLOAD + 1u] = {
        APISERVICE_OP_NOTIFY,
    };

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    /* Taken, so that the API Service does not try again, and counted. */
    TEST_ASSERT_TRUE(uartruntime_core_submit_apiservice_notify(
        &runtime, too_large, sizeof(too_large)));
    TEST_ASSERT_EQ_INT(1u, runtime.apiservice_notify_dropped);
    TEST_ASSERT_TRUE(!runtime.apiservice_notify_pending);
}

static void test_boot_notice_is_sent_once_the_transport_accepts_it(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = { .try_busy = true };
    const uartruntime_io_t io = fake_io(&transport);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartruntime_core_send_boot_notice(&runtime));
    TEST_ASSERT_EQ_INT(0u, transport.count);

    transport.try_busy = false;
    uartruntime_core_process(&runtime);
    TEST_ASSERT_EQ_INT(1u, transport.count);
    TEST_ASSERT_EQ_INT(uartlink_golden_boot_notice_frame_len,
                       transport.lengths[0]);
    TEST_ASSERT_TRUE(memcmp(uartlink_golden_boot_notice_frame,
                            transport.packets[0],
                            transport.lengths[0]) == 0);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE,
                       uartruntime_core_get_state(&runtime));
}

static void test_boot_notice_ends_the_initiator_session(void)
{
    uartruntime_core_t runtime;
    fake_transport_t transport = {0};
    const uartruntime_io_t io = fake_io(&transport);
    uartlink_initiator_fixture_t fixture;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    TEST_ASSERT_TRUE(establish_and_discover_apiservice(
                         &fixture, &runtime, &transport) != 0u);
    TEST_ASSERT_TRUE(fixture.active);

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartruntime_core_send_boot_notice(&runtime));
    deliver_all(&fixture, &transport);
    TEST_ASSERT_EQ_INT(1u, fixture.boot_notices);
    TEST_ASSERT_TRUE(!fixture.active);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE,
                       uartruntime_core_get_state(&runtime));
}

int main(void)
{
    test_boot_notice_is_sent_once_the_transport_accepts_it();
    test_boot_notice_ends_the_initiator_session();
    test_console_waits_for_credit_and_retries_busy_queue();
    test_console_overwrite_while_queue_is_busy_preserves_new_bytes();
    test_console_session_reset_resends_only_unaccepted_data();
    test_console_event_work_is_bounded();
    test_init_requires_a_nonblocking_transport_sink();
    test_receive_is_event_driven_and_opens_apiservice_credit();
    test_receive_defers_tx_while_transport_is_busy();
    test_apiservice_request_is_handed_over_and_rx_slot_retained(false);
    test_apiservice_request_is_handed_over_and_rx_slot_retained(true);
    test_apiservice_response_waits_for_the_transport();
    test_apiservice_empty_response_only_releases_the_rx_slot();
    test_apiservice_link_established_again_during_a_request();
    test_apiservice_refused_request_faults_the_link();
    test_apiservice_response_without_request_faults_the_link();
    test_apiservice_notify_is_sent_with_credit_and_one_at_a_time();
    test_apiservice_notify_waits_until_no_response_is_owed();
    test_apiservice_notify_larger_than_the_payload_is_dropped();
    test_try_send_busy_does_not_consume_credit_or_accept_packet();
    test_unexpected_try_send_error_is_an_invariant_fault();
    test_active_rx_overflow_faults_link();
    test_inactive_rx_overflow_does_not_poison_new_session();
    return 0;
}

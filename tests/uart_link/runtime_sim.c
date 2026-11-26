#include "runtime_sim.h"

#include "apiservice.h"
#include "test_support.h"
#include "uartlink_management.h"

#include <string.h>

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

uartruntime_io_t fake_io(fake_transport_t *transport)
{
    return (uartruntime_io_t) {
        .write_packet_try = fake_write_packet_try,
        .context = transport,
    };
}

void deliver_packet(uartlink_initiator_fixture_t *fixture,
                           fake_transport_t *transport,
                           uint16_t packet)
{
    for (uint16_t byte = 0u; byte < transport->lengths[packet]; byte++) {
        TEST_ASSERT_EQ_INT(UARTLINK_OK,
            uartlink_initiator_fixture_receive_byte(
                fixture, transport->packets[packet][byte]));
    }
}

void deliver_all(uartlink_initiator_fixture_t *fixture,
                        fake_transport_t *transport)
{
    for (uint16_t packet = 0u; packet < transport->count; packet++) {
        deliver_packet(fixture, transport, packet);
    }
    memset(transport, 0, sizeof(*transport));
}

void receive_frame(uartruntime_core_t *runtime,
                          const uint8_t *frame,
                          size_t frame_len)
{
    TEST_ASSERT_TRUE(frame_len <= UINT16_MAX);
    uartruntime_core_receive(runtime, frame, (uint16_t)frame_len);
}

uint8_t establish_and_discover_apiservice_with_mtu(
    uartlink_initiator_fixture_t *fixture,
    uartruntime_core_t *runtime,
    fake_transport_t *transport,
    uint16_t max_link_mtu)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    uartlink_initiator_fixture_init(fixture);
    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_establish_with(
            fixture, UARTLINK_LINK_VERSION_1, UARTLINK_LINK_VERSION_1,
            max_link_mtu, frame, sizeof(frame), &frame_len));
    receive_frame(runtime, frame, frame_len);

    /* Establishment reply and initial API Service credit are event-driven. */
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

    const uartlink_service_descriptor_t *apiservice = &fixture->descriptors[0];
    static const uint8_t contract[] = "bitcraze.api";
    TEST_ASSERT_BYTES_EQ(contract, apiservice->contract_id,
                         sizeof(contract) - 1u);
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(
        fixture, apiservice->handle));
    TEST_ASSERT_EQ_INT(
        APISERVICE_RX_CREDIT,
        uartlink_initiator_fixture_get_tx_credit(fixture, apiservice->handle));
    return apiservice->handle;
}

uint8_t establish_and_discover_apiservice(uartlink_initiator_fixture_t *fixture,
                                       uartruntime_core_t *runtime,
                                       fake_transport_t *transport)
{
    /* The camera profile MTU, which the Crazyflie offers and negotiates. */
    return establish_and_discover_apiservice_with_mtu(fixture, runtime, transport,
                                                   UARTRUNTIME_MAX_PAYLOAD_BYTES);
}

void grant_target_tx_credit(uartlink_initiator_fixture_t *fixture,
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

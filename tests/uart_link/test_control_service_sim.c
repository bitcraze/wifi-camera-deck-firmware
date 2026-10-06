#include "test_support.h"
#include "control_test_table.h"
#include "controlservice.h"
#include "runtime_sim.h"
#include "uartlink.h"
#include "uartruntime.h"

#include <string.h>

/* The deck half of the full chain: the real uartruntime_core and Control
 * Service, with the Initiator fixture standing in for the Crazyflie. */
typedef struct sim_t {
    uartruntime_core_t runtime;
    fake_transport_t transport;
    uartlink_initiator_fixture_t fixture;
    uint8_t control;
    uint16_t payload;
} sim_t;

static void sim_start(sim_t *sim, uint16_t max_link_mtu)
{
    memset(sim, 0, sizeof(*sim));
    control_test_use_table();

    const uartruntime_io_t io = fake_io(&sim->transport);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&sim->runtime, &io));
    sim->control = establish_and_discover_control_with_mtu(
        &sim->fixture, &sim->runtime, &sim->transport, max_link_mtu);

    const uartlink_service_descriptor_t *descriptor = &sim->fixture.descriptors[0];
    TEST_ASSERT_EQ_INT(sim->control, descriptor->handle);
    TEST_ASSERT_EQ_INT(0u, descriptor->major);
    TEST_ASSERT_EQ_INT(0u, descriptor->minor);

    /* The deck always asks for its own Link MTU, whatever larger MTU the
     * Initiator offers. This is the 64 bytes that the Crazyflie negotiates. */
    sim->payload = sim->fixture.negotiated_payload;
    TEST_ASSERT_EQ_INT(UARTRUNTIME_MAX_PAYLOAD_BYTES, sim->payload);
    TEST_ASSERT_EQ_INT(64u, sim->payload);
    TEST_ASSERT_EQ_INT(sim->payload,
                       uartlink_get_negotiated_payload(&sim->runtime.endpoint));
}

/* Send one request and take its response. The deck must answer with the
 * response and a credit update, and the Link must stay Active. */
static uint16_t sim_request(sim_t *sim, const uint8_t *request,
                            uint16_t request_len, uint8_t *response,
                            size_t response_capacity)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uint8_t service = 0u;
    uint16_t response_len = 0u;

    /* Let the deck send one response. */
    grant_target_tx_credit(&sim->fixture, &sim->runtime, sim->control, 1u);
    TEST_ASSERT_EQ_INT(0u, sim->transport.count);

    TEST_ASSERT_EQ_INT(CONTROLSERVICE_RX_CREDIT,
                       uartlink_initiator_fixture_get_tx_credit(&sim->fixture,
                                                                sim->control));
    TEST_ASSERT_EQ_INT(
        UARTLINK_OK,
        uartlink_initiator_fixture_make_normal_frame(
            &sim->fixture, sim->control, request, request_len,
            frame, sizeof(frame), &frame_len));
    TEST_ASSERT_EQ_INT(0u,
                       uartlink_initiator_fixture_get_tx_credit(&sim->fixture,
                                                                sim->control));
    receive_frame(&sim->runtime, frame, frame_len);

    /* The response and the replenished control credit. */
    TEST_ASSERT_EQ_INT(2u, sim->transport.count);
    deliver_all(&sim->fixture, &sim->transport);
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_take_rx(
        &sim->fixture, &service, response, response_capacity, &response_len));
    TEST_ASSERT_EQ_INT(sim->control, service);
    TEST_ASSERT_TRUE(response_len <= sim->payload);

    TEST_ASSERT_EQ_INT(CONTROLSERVICE_RX_CREDIT,
                       uartlink_initiator_fixture_get_tx_credit(&sim->fixture,
                                                                sim->control));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&sim->runtime));
    TEST_ASSERT_TRUE(sim->fixture.active);
    TEST_ASSERT_TRUE(!sim->fixture.faulted);
    return response_len;
}

static void sim_expect(sim_t *sim, const uint8_t *request, uint16_t request_len,
                       const uint8_t *expected, uint16_t expected_len)
{
    uint8_t response[UARTLINK_NORMAL_MAX_PAYLOAD];
    const uint16_t response_len =
        sim_request(sim, request, request_len, response, sizeof(response));

    TEST_ASSERT_EQ_INT(expected_len, response_len);
    TEST_ASSERT_BYTES_EQ(expected, response, response_len);
}

static uint16_t make_get(uint8_t *request, uint8_t request_id, const char *path)
{
    const size_t path_len = strlen(path);

    request[0] = CONTROLSERVICE_OP_GET;
    request[1] = request_id;
    request[2] = (uint8_t)path_len;
    memcpy(&request[3], path, path_len);
    return (uint16_t)(3u + path_len);
}

static uint16_t make_set_u8(uint8_t *request, uint8_t request_id,
                            const char *path, uint8_t value)
{
    uint16_t len = make_get(request, request_id, path);

    request[0] = CONTROLSERVICE_OP_SET;
    request[len++] = CONTROLSERVICE_VALUE_TYPE_U8;
    request[len++] = 1u;
    request[len++] = value;
    return len;
}

static void sim_set_u8_ok(sim_t *sim, uint8_t request_id, const char *path,
                          uint8_t value)
{
    uint8_t request[64];
    const uint16_t request_len = make_set_u8(request, request_id, path, value);
    const uint8_t expected[] = { CONTROLSERVICE_OP_OK, request_id };

    sim_expect(sim, request, request_len, expected, sizeof(expected));
}

static void sim_get_u8(sim_t *sim, uint8_t request_id, const char *path,
                       uint8_t value)
{
    uint8_t request[64];
    const uint16_t request_len = make_get(request, request_id, path);
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_VALUE, request_id, CONTROLSERVICE_VALUE_TYPE_U8, 1u, value,
    };

    sim_expect(sim, request, request_len, expected, sizeof(expected));
}

static void sim_expect_error(sim_t *sim, const uint8_t *request,
                             uint16_t request_len, uint8_t error_code)
{
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_ERROR, request[1], error_code, 0x00,
    };

    sim_expect(sim, request, request_len, expected, sizeof(expected));
}

static void test_set_then_get(uint16_t mtu)
{
    sim_t sim;

    sim_start(&sim, mtu);
    sim_set_u8_ok(&sim, 0x01, "test.u8_rw", 42u);
    TEST_ASSERT_EQ_INT(42, control_test_u8_rw);
    sim_get_u8(&sim, 0x02, "test.u8_rw", 42u);
}

static void test_schema_modules_probe(uint16_t mtu)
{
    sim_t sim;
    uint8_t request[64];
    const uint8_t expected[] = {
        CONTROLSERVICE_OP_VALUE, 0x2a, CONTROLSERVICE_VALUE_TYPE_BYTES, 0x01, 0x00,
    };

    sim_start(&sim, mtu);
    sim_expect(&sim, request, make_get(request, 0x2a, "meta.schema_modules"),
               expected, sizeof(expected));
}

/* With control credit 1, every response is followed by a credit replenish
 * that lets the next request through. The request_id wraps on the way. */
static void test_request_sequence_and_request_id_wrap(uint16_t mtu)
{
    sim_t sim;
    uint8_t request_id = 0xf0u;

    sim_start(&sim, mtu);
    for (unsigned int i = 0u; i < 40u; i++) {
        const uint8_t value = (uint8_t)(i * 3u);

        sim_set_u8_ok(&sim, request_id++, "test.u8_rw", value);
        sim_get_u8(&sim, request_id++, "test.u8_rw", value);
    }
    /* 80 requests from 0xf0: the request_id passed 0xff and 0x00. */
    TEST_ASSERT_EQ_INT(0x40, request_id);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&sim.runtime));

    sim_get_u8(&sim, 0xff, "test.u8_rw", 117u);
    sim_get_u8(&sim, 0x00, "test.u8_rw", 117u);
}

static void test_errors_are_delivered_and_link_stays_active(uint16_t mtu)
{
    sim_t sim;
    uint8_t request[64];
    uint16_t request_len;

    sim_start(&sim, mtu);

    request_len = make_set_u8(request, 0x10, "test.u8_r", 9u);
    sim_expect_error(&sim, request, request_len,
                     CONTROLSERVICE_ERROR_OPERATION_NOT_SUPPORTED);
    request_len = make_get(request, 0x11, "test.u8_w");
    sim_expect_error(&sim, request, request_len,
                     CONTROLSERVICE_ERROR_OPERATION_NOT_SUPPORTED);
    request_len = make_get(request, 0x12, "no.such_path");
    sim_expect_error(&sim, request, request_len,
                     CONTROLSERVICE_ERROR_UNKNOWN_PATH);
    request_len = make_set_u8(request, 0x13, "test.u8_range", 101u);
    sim_expect_error(&sim, request, request_len,
                     CONTROLSERVICE_ERROR_INVALID_VALUE);
    request_len = make_set_u8(request, 0x14, "test.i32_rw", 1u);
    sim_expect_error(&sim, request, request_len,
                     CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE);
    request_len = make_get(request, 0x15, "test.u8_rw");
    request[0] = CONTROLSERVICE_OP_CMD;
    sim_expect_error(&sim, request, request_len,
                     CONTROLSERVICE_ERROR_UNKNOWN_OPERATION);
    request_len = make_get(request, 0x16, "test.u8_rw.");
    sim_expect_error(&sim, request, request_len,
                     CONTROLSERVICE_ERROR_MALFORMED_MESSAGE);

    /* The service still works after the errors. */
    sim_set_u8_ok(&sim, 0x17, "test.u8_rw", 5u);
    sim_get_u8(&sim, 0x18, "test.u8_rw", 5u);
}

/* A SET request that fills the negotiated payload exactly: a long path plus a
 * string value. */
static void test_largest_fit_request(uint16_t mtu)
{
    sim_t sim;
    uint8_t request[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t len = 0u;

    sim_start(&sim, mtu);

    /* 5 bytes of header and lengths, the rest split between path and value. */
    const uint8_t path_len = (uint8_t)((sim.payload - 5u) / 2u);
    const uint8_t value_len = (uint8_t)(sim.payload - 5u - path_len);

    request[len++] = CONTROLSERVICE_OP_SET;
    request[len++] = 0x20;
    request[len++] = path_len;
    memcpy(&request[len], "test.", 5u);
    memset(&request[len + 5u], 'x', path_len - 5u);
    len = (uint16_t)(len + path_len);
    request[len++] = CONTROLSERVICE_VALUE_TYPE_STRING;
    request[len++] = value_len;
    memset(&request[len], 'v', value_len);
    len = (uint16_t)(len + value_len);
    TEST_ASSERT_EQ_INT(sim.payload, len);

    sim_expect_error(&sim, request, len, CONTROLSERVICE_ERROR_UNKNOWN_PATH);
    sim_get_u8(&sim, 0x21, "test.u8_rw", 1u);
}

/* A VALUE response is 4 bytes plus the value. A string that makes the
 * response one byte longer than the negotiated payload cannot be sent. */
static void test_string_value_at_and_past_the_negotiated_payload(uint16_t mtu)
{
    sim_t sim;
    uint8_t request[64];
    uint8_t response[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t request_len;
    uint16_t response_len;

    sim_start(&sim, mtu);
    const uint8_t longest = (uint8_t)(sim.payload - 4u);

    control_test_string_len = longest;
    request_len = make_get(request, 0x30, "test.string_fn");
    response_len = sim_request(&sim, request, request_len,
                               response, sizeof(response));
    TEST_ASSERT_EQ_INT(sim.payload, response_len);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             CONTROLSERVICE_OP_VALUE, 0x30,
                             CONTROLSERVICE_VALUE_TYPE_STRING, longest }),
                         response, 4u);
    for (uint16_t i = 4u; i < response_len; i++) {
        TEST_ASSERT_EQ_INT('a', response[i]);
    }

    /* Too long: ERROR internal_error is sent, the control credit is
     * replenished (checked in sim_request) and the next request is answered. */
    control_test_string_len = (uint8_t)(longest + 1u);
    request_len = make_get(request, 0x31, "test.string_fn");
    sim_expect_error(&sim, request, request_len,
                     CONTROLSERVICE_ERROR_INTERNAL_ERROR);
    sim_get_u8(&sim, 0x32, "test.u8_rw", 1u);
}

static void run_all(uint16_t mtu)
{
    test_set_then_get(mtu);
    test_schema_modules_probe(mtu);
    test_request_sequence_and_request_id_wrap(mtu);
    test_errors_are_delivered_and_link_stays_active(mtu);
    test_largest_fit_request(mtu);
    test_string_value_at_and_past_the_negotiated_payload(mtu);
}

int main(void)
{
    /* The Initiator offers the MTU of the Crazyflie, then larger ones. The
     * negotiated payload is 64 bytes in every case. */
    run_all(64u);
    run_all(UARTLINK_NORMAL_MAX_PAYLOAD);
    run_all(UARTLINK_LINK_MAX_MTU);
    return 0;
}

#include "test_support.h"
#include "controlservice.h"
#include "uartruntime_core.h"
#include "uartlink_initiator_fixture.h"
#include "uartlink_management.h"
#include "value.h"

#include <string.h>

typedef struct fake_uart_t {
    uint8_t rx[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t rx_len;
    size_t rx_pos;
    uint8_t tx[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t tx_len;
    bool fail_next_write;
    uint32_t write_calls;
    uint32_t rx_overflows;
    uint32_t tx_faults;
} fake_uart_t;

static bool fake_read_byte(void *context, uint8_t *byte)
{
    fake_uart_t *uart = context;
    if (uart->rx_pos >= uart->rx_len) {
        return false;
    }
    *byte = uart->rx[uart->rx_pos++];
    return true;
}

static bool fake_write_bytes(void *context, const uint8_t *bytes, size_t length)
{
    fake_uart_t *uart = context;
    uart->write_calls++;
    if (uart->fail_next_write) {
        uart->fail_next_write = false;
        return false;
    }
    if (length > sizeof(uart->tx)) {
        return false;
    }
    memcpy(uart->tx, bytes, length);
    uart->tx_len = length;
    return true;
}

static uint32_t fake_get_overflows(void *context)
{
    return ((fake_uart_t *)context)->rx_overflows;
}

static uint32_t fake_get_tx_faults(void *context)
{
    return ((fake_uart_t *)context)->tx_faults;
}

static uartruntime_io_t fake_io(fake_uart_t *uart)
{
    return (uartruntime_io_t) {
        .read_byte = fake_read_byte,
        .write_bytes = fake_write_bytes,
        .get_rx_overflows = fake_get_overflows,
        .get_tx_faults = fake_get_tx_faults,
        .context = uart,
    };
}

static void queue_rx(fake_uart_t *uart, const uint8_t *bytes, size_t length)
{
    TEST_ASSERT_TRUE(length <= sizeof(uart->rx));
    memcpy(uart->rx, bytes, length);
    uart->rx_len = length;
    uart->rx_pos = 0u;
}

static void clear_tx(fake_uart_t *uart)
{
    uart->tx_len = 0u;
}

static void deliver_tx(uartlink_initiator_fixture_t *fixture, fake_uart_t *uart)
{
    TEST_ASSERT_TRUE(uart->tx_len > 0u);
    for (size_t i = 0u; i < uart->tx_len; i++) {
        TEST_ASSERT_EQ_INT(UARTLINK_OK,
                           uartlink_initiator_fixture_receive_byte(fixture,
                                                                   uart->tx[i]));
    }
    clear_tx(uart);
}

static uint16_t pending_tx_credit_total(
    const uartlink_initiator_fixture_t *fixture)
{
    uint16_t total = 0u;
    for (size_t service = 1u; service < 256u; service++) {
        total += fixture->pending_tx_credit[service];
    }
    return total;
}

static uint8_t discover_and_bind_runtime_control(
    uartlink_initiator_fixture_t *fixture,
    uartruntime_core_t *runtime,
    fake_uart_t *uart)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    /* Credit may arrive before discovery; it does not establish a binding. */
    uartruntime_core_step(runtime);
    deliver_tx(fixture, uart);
    TEST_ASSERT_TRUE(!fixture->bindings[0].used);

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_count(
                           fixture, frame, sizeof(frame), &frame_len));
    queue_rx(uart, frame, frame_len);
    uartruntime_core_step(runtime);
    deliver_tx(fixture, uart);
    TEST_ASSERT_TRUE(fixture->service_count_known);
    TEST_ASSERT_EQ_INT(1u, fixture->service_count);

    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_get_service_descriptor(
                           fixture, 0u, frame, sizeof(frame), &frame_len));
    queue_rx(uart, frame, frame_len);
    uartruntime_core_step(runtime);
    deliver_tx(fixture, uart);
    TEST_ASSERT_TRUE(fixture->descriptor_present[0]);

    const uartlink_service_descriptor_t *control = &fixture->descriptors[0];
    static const uint8_t control_contract[] = "bitcraze.control";
    TEST_ASSERT_EQ_INT(sizeof(control_contract) - 1u, control->contract_id_len);
    TEST_ASSERT_BYTES_EQ(control_contract, control->contract_id,
                         control->contract_id_len);
    TEST_ASSERT_EQ_INT(0u, control->major);
    TEST_ASSERT_EQ_INT(0u, control->minor);
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(
        fixture, control->handle));
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_RX_CREDIT,
                       uartlink_initiator_fixture_get_tx_credit(
                           fixture, control->handle));
    return control->handle;
}

static uint8_t establish_runtime(uartlink_initiator_fixture_t *fixture,
                                 uartruntime_core_t *runtime,
                                 fake_uart_t *uart)
{
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    uartlink_initiator_fixture_init(fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_establish(
                           fixture, frame, sizeof(frame), &frame_len));
    queue_rx(uart, frame, frame_len);
    uartruntime_core_step(runtime);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(runtime));
    deliver_tx(fixture, uart);
    TEST_ASSERT_TRUE(fixture->active);
    TEST_ASSERT_EQ_INT(1u, fixture->active_link_version);
    TEST_ASSERT_EQ_INT(64u, fixture->negotiated_payload);
    return discover_and_bind_runtime_control(fixture, runtime, uart);
}

static void test_runtime_static_configuration_establishes_v1_mtu64(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));

    uartlink_initiator_fixture_t fixture;
    const uint8_t control_handle = establish_runtime(&fixture, &runtime, &uart);
    TEST_ASSERT_TRUE(control_handle != 0u);
    TEST_ASSERT_EQ_INT(1u, uartlink_get_active_link_version(&runtime.endpoint));
    TEST_ASSERT_EQ_INT(64u, uartlink_get_negotiated_payload(&runtime.endpoint));
    TEST_ASSERT_TRUE(fixture.service_count_known);
    TEST_ASSERT_TRUE(fixture.descriptor_present[0]);
}

static void test_runtime_establishment_reply_precedes_service_credit(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uartlink_initiator_fixture_init(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_establish(
                           &fixture, frame, sizeof(frame), &frame_len));
    queue_rx(&uart, frame, frame_len);

    uartruntime_core_step(&runtime);
    deliver_tx(&fixture, &uart);
    TEST_ASSERT_TRUE(fixture.active);
    TEST_ASSERT_EQ_INT(0u, pending_tx_credit_total(&fixture));

    uartruntime_core_step(&runtime);
    deliver_tx(&fixture, &uart);
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_RX_CREDIT,
                       pending_tx_credit_total(&fixture));
}

static void test_runtime_rejected_establishment_has_no_service_burst(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uartlink_initiator_fixture_init(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_establish_with(
                           &fixture, 2u, 2u, 64u,
                           frame, sizeof(frame), &frame_len));
    queue_rx(&uart, frame, frame_len);

    uartruntime_core_step(&runtime);
    deliver_tx(&fixture, &uart);
    TEST_ASSERT_TRUE(!fixture.active);
    TEST_ASSERT_EQ_INT(UARTLINK_ESTABLISH_NO_COMMON_LINK_VERSION,
                       fixture.last_establish_status);

    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(0u, uart.tx_len);
    TEST_ASSERT_EQ_INT(0u,
                       uartruntime_core_get_control_credit_open_attempts(&runtime));
    TEST_ASSERT_EQ_INT(0u,
                       uartruntime_core_get_control_rx_advertised_credit(&runtime));
}

static void test_runtime_uses_discovered_control_binding(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uartlink_initiator_fixture_t fixture;
    const uint8_t control_handle = establish_runtime(&fixture, &runtime, &uart);

    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_credit_update(
                           &fixture, control_handle, 1u,
                           frame, sizeof(frame), &frame_len));
    queue_rx(&uart, frame, frame_len);
    uartruntime_core_step(&runtime);
    clear_tx(&uart);

    const uint8_t request[] = {
        CONTROLSERVICE_OP_GET, 0x2a, 0x13,
        'm','e','t','a','.','s','c','h','e','m','a','_','m','o','d','u','l','e','s',
    };
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_normal_frame(
                           &fixture, control_handle,
                           request, sizeof(request),
                           frame, sizeof(frame), &frame_len));
    queue_rx(&uart, frame, frame_len);
    uartruntime_core_step(&runtime);
    deliver_tx(&fixture, &uart);

    uint8_t service = 0u;
    uint8_t response[8];
    uint16_t response_len = 0u;
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_take_rx(
        &fixture, &service, response, sizeof(response), &response_len));
    TEST_ASSERT_EQ_INT(control_handle, service);
    TEST_ASSERT_BYTES_EQ(((const uint8_t[]){
                             CONTROLSERVICE_OP_VALUE, 0x2a,
                             CONTROLSERVICE_VALUE_TYPE_BYTES, 0x01, 0x00 }),
                         response, response_len);
    TEST_ASSERT_TRUE(fixture.service_count_known);
}

static void test_runtime_reestablishment_resets_control_session(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uartlink_initiator_fixture_t fixture;
    const uint8_t old_control_handle = establish_runtime(&fixture, &runtime, &uart);
    const uint16_t generation = uartlink_get_session_generation(&runtime.endpoint);

    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_establish(
                           &fixture, frame, sizeof(frame), &frame_len));
    queue_rx(&uart, frame, frame_len);
    uartruntime_core_step(&runtime);
    deliver_tx(&fixture, &uart);
    TEST_ASSERT_TRUE(fixture.active);
    TEST_ASSERT_TRUE(!fixture.bindings[0].used);
    TEST_ASSERT_TRUE(!fixture.service_count_known);
    TEST_ASSERT_TRUE(!fixture.descriptor_present[0]);
    TEST_ASSERT_TRUE(uartlink_get_session_generation(&runtime.endpoint) > generation);
    TEST_ASSERT_EQ_INT(0u, uartlink_get_tx_credit(
                                    &runtime.endpoint, old_control_handle));
    const uint8_t new_control_handle = discover_and_bind_runtime_control(
        &fixture, &runtime, &uart);
    TEST_ASSERT_TRUE(new_control_handle != 0u);
    TEST_ASSERT_TRUE(fixture.bindings[0].used);
    TEST_ASSERT_EQ_INT(new_control_handle, fixture.bindings[0].handle);
}

static void test_runtime_rx_overflow_faults_active_link(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uartlink_initiator_fixture_t fixture;
    (void)establish_runtime(&fixture, &runtime, &uart);
    uart.rx_overflows = 1u;
    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_rx_overflows(&runtime));
    TEST_ASSERT_EQ_INT(0u, uartruntime_core_get_write_failures(&runtime));
}

static void test_inactive_rx_overflow_does_not_fault_new_session(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    uartlink_initiator_fixture_t fixture;
    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t frame_len = 0u;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uart.rx_overflows = 1u;
    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE,
                       uartruntime_core_get_state(&runtime));

    uartlink_initiator_fixture_init(&fixture);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_initiator_fixture_make_establish(
                           &fixture, frame, sizeof(frame), &frame_len));
    queue_rx(&uart, frame, frame_len);
    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_rx_overflows(&runtime));
    deliver_tx(&fixture, &uart);
    TEST_ASSERT_TRUE(fixture.active);
}

static void test_inactive_tx_fault_discards_taken_bootstrap_and_is_not_retried(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    uint8_t taken[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t taken_len = 0u;
    uartlink_tx_info_t taken_info;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_boot_notice(&runtime.endpoint));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&runtime.endpoint,
                                        taken, sizeof(taken),
                                        &taken_len, &taken_info));
    TEST_ASSERT_TRUE(taken_len > 0u);
    TEST_ASSERT_EQ_INT(UARTLINK_TX_KIND_LINK_MANAGEMENT, taken_info.kind);

    uart.tx_faults = 1u;
    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_write_failures(&runtime));
    TEST_ASSERT_EQ_INT(0u, uartruntime_core_get_rx_overflows(&runtime));
    TEST_ASSERT_EQ_INT(0u, uart.write_calls);

    taken_len = 99u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&runtime.endpoint,
                                        taken, sizeof(taken),
                                        &taken_len, &taken_info));
    TEST_ASSERT_EQ_INT(0u, taken_len);

    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(0u, uart.write_calls);
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_write_failures(&runtime));
}

static void test_active_tx_fault_discards_taken_unit_and_fail_stops(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    uartlink_initiator_fixture_t fixture;
    uint8_t taken[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t taken_len = 0u;
    uartlink_tx_info_t taken_info;

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    const uint8_t control_handle = establish_runtime(&fixture, &runtime, &uart);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_ACTIVE,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_credit_update(
                           &runtime.endpoint, control_handle,
                           CONTROLSERVICE_RX_CREDIT));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&runtime.endpoint,
                                        taken, sizeof(taken),
                                        &taken_len, &taken_info));
    TEST_ASSERT_TRUE(taken_len > 0u);

    const uint32_t calls_before_fault = uart.write_calls;
    uart.tx_faults = 1u;
    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_write_failures(&runtime));
    TEST_ASSERT_EQ_INT(calls_before_fault, uart.write_calls);

    taken_len = 99u;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&runtime.endpoint,
                                        taken, sizeof(taken),
                                        &taken_len, &taken_info));
    TEST_ASSERT_EQ_INT(0u, taken_len);
}

static void test_inactive_bootstrap_write_failure_faults_and_is_not_retried(void)
{
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_INACTIVE,
                       uartruntime_core_get_state(&runtime));
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_boot_notice(&runtime.endpoint));

    uart.fail_next_write = true;
    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(1u, uart.write_calls);
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_write_failures(&runtime));
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));

    uint8_t discarded[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t discarded_len = 99u;
    uartlink_tx_info_t discarded_info;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&runtime.endpoint,
                                        discarded, sizeof(discarded),
                                        &discarded_len, &discarded_info));
    TEST_ASSERT_EQ_INT(0u, discarded_len);

    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(1u, uart.write_calls);
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_write_failures(&runtime));
}

static void test_runtime_write_failure_is_fatal_and_never_retried(void)
{
    TEST_ASSERT_EQ_INT(UARTLINK_ERR_BAD_ARGUMENT,
                       uartruntime_core_init(NULL, NULL));
    uartruntime_core_t runtime;
    fake_uart_t uart = {0};
    const uartruntime_io_t io = fake_io(&uart);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartruntime_core_init(&runtime, &io));
    uartlink_initiator_fixture_t fixture;
    const uint8_t control_handle = establish_runtime(&fixture, &runtime, &uart);
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_send_credit_update(
                           &runtime.endpoint, control_handle,
                           CONTROLSERVICE_RX_CREDIT));

    const uint32_t calls_before_failure = uart.write_calls;
    uart.fail_next_write = true;
    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_write_failures(&runtime));
    TEST_ASSERT_EQ_INT(calls_before_failure + 1u, uart.write_calls);
    TEST_ASSERT_EQ_INT(0u, uart.tx_len);
    TEST_ASSERT_EQ_INT(UARTLINK_LINK_FAULT,
                       uartruntime_core_get_state(&runtime));
    uint8_t discarded[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t discarded_len = 99u;
    uartlink_tx_info_t discarded_info;
    TEST_ASSERT_EQ_INT(UARTLINK_OK,
                       uartlink_take_tx(&runtime.endpoint,
                                        discarded, sizeof(discarded),
                                        &discarded_len, &discarded_info));
    TEST_ASSERT_EQ_INT(0u, discarded_len);

    uartruntime_core_step(&runtime);
    TEST_ASSERT_EQ_INT(calls_before_failure + 1u, uart.write_calls);
    TEST_ASSERT_EQ_INT(1u, uartruntime_core_get_write_failures(&runtime));
}

int main(void)
{
    test_runtime_static_configuration_establishes_v1_mtu64();
    test_runtime_establishment_reply_precedes_service_credit();
    test_runtime_rejected_establishment_has_no_service_burst();
    test_runtime_uses_discovered_control_binding();
    test_runtime_reestablishment_resets_control_session();
    test_runtime_rx_overflow_faults_active_link();
    test_inactive_rx_overflow_does_not_fault_new_session();
    test_inactive_tx_fault_discards_taken_bootstrap_and_is_not_retried();
    test_active_tx_fault_discards_taken_unit_and_fail_stops();
    test_inactive_bootstrap_write_failure_faults_and_is_not_retried();
    test_runtime_write_failure_is_fatal_and_never_retried();
    return 0;
}

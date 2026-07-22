#include "uartruntime_core.h"

#include <string.h>

#include "controlservice.h"

#define UARTRUNTIME_CONTROL_HANDLE 1u

/*
 * Keep this catalog aligned with runtime_dispatch_rx(): every catalog service
 * must have an RX handler and an explicit receive-credit release policy here.
 */
static const uartlink_service_descriptor_t s_uart_services[] = {
    {
        .handle = UARTRUNTIME_CONTROL_HANDLE,
        .major = CONTROLSERVICE_VERSION_MAJOR,
        .minor = CONTROLSERVICE_VERSION_MINOR,
        .contract_id_len = 16u,
        .contract_id = {
            'b', 'i', 't', 'c', 'r', 'a', 'z', 'e',
            '.', 'c', 'o', 'n', 't', 'r', 'o', 'l',
        },
    },
};

static void runtime_clear_control_session_state(uartruntime_core_t *runtime)
{
    memset(runtime->pending_control_response, 0, sizeof(runtime->pending_control_response));
    runtime->pending_control_response_len = 0u;
    runtime->control_response_pending = false;
    runtime->control_response_waiting_for_tx_ack = false;
    runtime->control_credit_replenish_pending = false;
}

static void runtime_sync_link_session(uartruntime_core_t *runtime)
{
    const uint16_t session_generation =
        uartlink_get_session_generation(&runtime->endpoint);

    if (runtime->observed_link_session_generation ==
        session_generation) {
        return;
    }

    runtime->observed_link_session_generation = session_generation;
    runtime->rx_overflow_fault_pending = false;
    runtime_clear_control_session_state(runtime);
}

static void runtime_maybe_open_control_credit(uartruntime_core_t *runtime)
{
    if (runtime->control_response_pending ||
        runtime->control_response_waiting_for_tx_ack ||
        runtime->control_credit_replenish_pending) {
        return;
    }

    if (uartlink_get_state(&runtime->endpoint) != UARTLINK_LINK_ACTIVE ||
        uartlink_get_active_link_version(&runtime->endpoint) != UARTLINK_LINK_VERSION_1) {
        return;
    }

    if (uartlink_get_rx_advertised_credit(&runtime->endpoint,
                                           UARTRUNTIME_CONTROL_HANDLE) > 0u) {
        return;
    }

    runtime->control_credit_open_attempts++;
    if (uartlink_send_credit_update(&runtime->endpoint,
                                    UARTRUNTIME_CONTROL_HANDLE,
                                    CONTROLSERVICE_RX_CREDIT) == UARTLINK_OK) {
        runtime->control_credit_open_successes++;
    } else {
        runtime->control_credit_open_failures++;
    }
}

static void runtime_maybe_replenish_control_credit(uartruntime_core_t *runtime)
{
    if (!runtime->control_credit_replenish_pending) {
        return;
    }

    if (uartlink_release_rx_slot(&runtime->endpoint,
                                 UARTRUNTIME_CONTROL_HANDLE) == UARTLINK_OK) {
        runtime->control_credit_replenish_pending = false;
    }
}

static void runtime_maybe_send_pending_control_response(
    uartruntime_core_t *runtime)
{
    if (!runtime->control_response_pending) {
        return;
    }

    if (uartlink_send_normal_frame(&runtime->endpoint,
                                   UARTRUNTIME_CONTROL_HANDLE,
                                   runtime->pending_control_response,
                                   runtime->pending_control_response_len) == UARTLINK_OK) {
        runtime->control_response_pending = false;
        runtime->pending_control_response_len = 0u;
        runtime->control_response_waiting_for_tx_ack = true;
    }
}

static void runtime_dispatch_rx(uartruntime_core_t *runtime)
{
    uint8_t service = 0u;
    uint8_t request[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint8_t response[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t request_len = 0u;
    uint16_t response_len = 0u;

    if (runtime->control_response_pending ||
        runtime->control_response_waiting_for_tx_ack) {
        return;
    }

    if (uartlink_take_rx(&runtime->endpoint,
                         &service,
                         request,
                         sizeof(request),
                         &request_len) != UARTLINK_OK ||
        service != UARTRUNTIME_CONTROL_HANDLE) {
        return;
    }

    if (controlservice_handle_request_message(request,
                                              request_len,
                                              response,
                                              sizeof(response),
                                              &response_len) &&
        response_len > 0u) {
        memcpy(runtime->pending_control_response, response, response_len);
        runtime->pending_control_response_len = response_len;
        runtime->control_response_pending = true;
    } else {
        runtime->control_credit_replenish_pending = true;
    }
}

static void runtime_observe_tx_faults(uartruntime_core_t *runtime)
{
    if (runtime->io.get_tx_faults == NULL) {
        return;
    }

    const uint32_t tx_faults =
        runtime->io.get_tx_faults(runtime->io.context);
    if (tx_faults == runtime->observed_tx_faults) {
        return;
    }

    runtime->write_failures += tx_faults - runtime->observed_tx_faults;
    runtime->observed_tx_faults = tx_faults;
    uartlink_force_fault(&runtime->endpoint);
    runtime_clear_control_session_state(runtime);
}

int32_t uartruntime_core_init(uartruntime_core_t *runtime,
                              const uartruntime_io_t *io)
{
    if (runtime == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    memset(runtime, 0, sizeof(*runtime));
    if (io != NULL) {
        runtime->io = *io;
    }

    const uartlink_target_config_t config = {
        .min_link_version = UARTLINK_LINK_VERSION_1,
        .max_link_version = UARTLINK_LINK_VERSION_1,
        .link_mtu = 64u,
        .catalog = s_uart_services,
        .service_states = runtime->service_states,
        .service_count = (uint8_t)(sizeof(s_uart_services) /
                                   sizeof(s_uart_services[0])),
    };
    const int32_t result = uartlink_target_init(&runtime->endpoint, &config);
    if (result != UARTLINK_OK) {
        return result;
    }
    runtime->observed_link_session_generation =
        uartlink_get_session_generation(&runtime->endpoint);
    return UARTLINK_OK;
}

void uartruntime_core_step(uartruntime_core_t *runtime)
{
    uint8_t byte;
    uint8_t tx[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t tx_len = 0;
    uartlink_tx_info_t tx_info;

    if (runtime == NULL) {
        return;
    }

    runtime_observe_tx_faults(runtime);

    if (runtime->io.get_rx_overflows != NULL) {
        const uint32_t rx_overflows =
            runtime->io.get_rx_overflows(runtime->io.context);
        if (rx_overflows != runtime->rx_overflows) {
            runtime->rx_overflows = rx_overflows;
            runtime->rx_overflow_fault_pending = true;
        }
    }

    if (runtime->rx_overflow_fault_pending &&
        uartlink_get_state(&runtime->endpoint) == UARTLINK_LINK_ACTIVE) {
        uartlink_force_fault(&runtime->endpoint);
        runtime->rx_overflow_fault_pending = false;
    }

    if (runtime->io.read_byte != NULL) {
        while (runtime->io.read_byte(runtime->io.context, &byte)) {
            runtime->rx_bytes++;
            (void)uartlink_receive_byte(&runtime->endpoint, byte);
        }
    }

    runtime_sync_link_session(runtime);

    if (runtime->rx_overflow_fault_pending &&
        uartlink_get_state(&runtime->endpoint) == UARTLINK_LINK_ACTIVE) {
        uartlink_force_fault(&runtime->endpoint);
        runtime->rx_overflow_fault_pending = false;
    }

    runtime_dispatch_rx(runtime);
    runtime_maybe_send_pending_control_response(runtime);
    runtime_maybe_replenish_control_credit(runtime);
    runtime_maybe_open_control_credit(runtime);

    if (runtime->io.write_bytes == NULL) {
        return;
    }

    runtime_observe_tx_faults(runtime);
    if (uartlink_take_tx(&runtime->endpoint, tx, sizeof(tx), &tx_len, &tx_info) != UARTLINK_OK ||
        tx_len == 0u) {
        return;
    }

    if (!runtime->io.write_bytes(runtime->io.context, tx, tx_len)) {
        runtime->write_failures++;
        uartlink_force_fault(&runtime->endpoint);
        runtime_clear_control_session_state(runtime);
        return;
    }

    if (uartlink_ack_tx(&runtime->endpoint) == UARTLINK_OK) {
        runtime->tx_bytes += (uint32_t)tx_len;
        if (runtime->control_response_waiting_for_tx_ack &&
            tx_info.kind == UARTLINK_TX_KIND_NORMAL_SERVICE &&
            tx_info.service == UARTRUNTIME_CONTROL_HANDLE) {
            runtime->control_response_waiting_for_tx_ack = false;
            runtime->control_credit_replenish_pending = true;
            runtime_maybe_replenish_control_credit(runtime);
        }
    }
}

uartlink_link_state_t uartruntime_core_get_state(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return UARTLINK_LINK_FAULT;
    }

    return uartlink_get_state(&runtime->endpoint);
}

const uartlink_link_counters_t *uartruntime_core_get_counters(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return NULL;
    }

    return uartlink_get_counters(&runtime->endpoint);
}

uint32_t uartruntime_core_get_rx_bytes(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return 0u;
    }

    return runtime->rx_bytes;
}

uint32_t uartruntime_core_get_tx_bytes(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return 0u;
    }

    return runtime->tx_bytes;
}

uint32_t uartruntime_core_get_write_failures(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return 0u;
    }

    return runtime->write_failures;
}

uint32_t uartruntime_core_get_rx_overflows(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return 0u;
    }

    return runtime->rx_overflows;
}

uint32_t uartruntime_core_get_control_credit_open_attempts(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return 0u;
    }

    return runtime->control_credit_open_attempts;
}

uint32_t uartruntime_core_get_control_credit_open_successes(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return 0u;
    }

    return runtime->control_credit_open_successes;
}

uint32_t uartruntime_core_get_control_credit_open_failures(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return 0u;
    }

    return runtime->control_credit_open_failures;
}

uint8_t uartruntime_core_get_control_rx_advertised_credit(
    const uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return 0u;
    }

    return uartlink_get_rx_advertised_credit(&runtime->endpoint,
                                             UARTRUNTIME_CONTROL_HANDLE);
}

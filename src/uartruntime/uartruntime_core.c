#include "uartruntime_core.h"

#include <string.h>

#include "apiservice.h"

#define UARTRUNTIME_CONSOLE_HANDLE 2u

/* A request is at most the negotiated payload, and the API Service must
 * be able to take any request that arrives. */
_Static_assert(UARTRUNTIME_MAX_PAYLOAD_BYTES <= APISERVICE_MAX_MESSAGE_BYTES,
               "API Service request buffer is smaller than the Link MTU");

static const uartlink_service_descriptor_t s_uart_services[] = {
    {
        .handle = UARTRUNTIME_APISERVICE_HANDLE,
        .major = APISERVICE_VERSION_MAJOR,
        .minor = APISERVICE_VERSION_MINOR,
        .contract_id_len = APISERVICE_CONTRACT_ID_LEN,
        .contract_id = APISERVICE_CONTRACT_ID,
    },
    {
        .handle = UARTRUNTIME_CONSOLE_HANDLE,
        .major = CONSOLESERVICE_VERSION_MAJOR,
        .minor = CONSOLESERVICE_VERSION_MINOR,
        .contract_id_len = CONSOLESERVICE_CONTRACT_ID_LEN,
        .contract_id = CONSOLESERVICE_CONTRACT_ID,
    },
};

static void runtime_clear_console_session_state(uartruntime_core_t *runtime)
{
    /* Clear the frame waiting for queue space. Keep the buffered console bytes. */
    runtime->pending_console_end_position = 0u;
    runtime->console_waiting_for_tx_ack = false;
    runtime->console_pending_is_loss_marker = false;
}

static void runtime_clear_apiservice_session_state(uartruntime_core_t *runtime)
{
    memset(runtime->pending_apiservice_response, 0,
           sizeof(runtime->pending_apiservice_response));
    runtime->pending_apiservice_response_len = 0u;
    runtime->apiservice_response_pending = false;
    runtime->apiservice_response_waiting_for_tx_ack = false;
    runtime->apiservice_credit_replenish_pending = false;
    /* A NOTIFY that was queued in the old session is lost. The pending one
     * is kept: it is the current value of a path, whatever the session. */
    if (runtime->apiservice_notify_waiting_for_tx_ack) {
        runtime->apiservice_notify_waiting_for_tx_ack = false;
        apiservice_notify_handler_ready();
    }
}

static void runtime_sync_link_session(uartruntime_core_t *runtime)
{
    const uint16_t generation =
        uartlink_get_session_generation(&runtime->endpoint);
    if (runtime->observed_link_session_generation == generation) {
        return;
    }

    runtime->observed_link_session_generation = generation;
    runtime_clear_apiservice_session_state(runtime);
    runtime_clear_console_session_state(runtime);
}

static void runtime_maybe_send_console(uartruntime_core_t *runtime)
{
    bool is_loss_marker = false;
    uint16_t payload_limit;
    size_t length;

    if (runtime->console_spool == NULL || runtime->console_waiting_for_tx_ack ||
        uartlink_get_state(&runtime->endpoint) != UARTLINK_LINK_ACTIVE ||
        uartlink_get_tx_credit(&runtime->endpoint,
                               UARTRUNTIME_CONSOLE_HANDLE) == 0u) {
        return;
    }

    payload_limit = uartlink_get_negotiated_payload(&runtime->endpoint);
    if (payload_limit > sizeof(runtime->pending_console_payload)) {
        payload_limit = sizeof(runtime->pending_console_payload);
    }
    /* Copy bytes and their end position under one lock, then allow new writes. */
    const uintptr_t lock_state = consoleservice_lock_spool();
    length = consoleservice_peek_spool(runtime->console_spool,
                                       runtime->pending_console_payload,
                                       payload_limit,
                                       &is_loss_marker);
    runtime->pending_console_end_position =
        runtime->console_spool->send_position + (is_loss_marker ? 0u : length);
    consoleservice_unlock_spool(lock_state);
    if (length == 0u) {
        return;
    }

    runtime->console_pending_is_loss_marker = is_loss_marker;
    if (uartlink_send_normal_frame(&runtime->endpoint,
                                   UARTRUNTIME_CONSOLE_HANDLE,
                                   runtime->pending_console_payload,
                                   (uint16_t)length) == UARTLINK_OK) {
        runtime->console_waiting_for_tx_ack = true;
    }
}

static void runtime_maybe_open_apiservice_credit(uartruntime_core_t *runtime)
{
    /* While a request is in progress, also one from an older session, the
     * request buffer of the API Service is not free. */
    if (runtime->apiservice_request_in_progress ||
        runtime->apiservice_response_pending ||
        runtime->apiservice_response_waiting_for_tx_ack ||
        runtime->apiservice_credit_replenish_pending ||
        uartlink_get_state(&runtime->endpoint) != UARTLINK_LINK_ACTIVE ||
        uartlink_get_active_link_version(&runtime->endpoint) !=
            UARTLINK_LINK_VERSION_1 ||
        uartlink_get_rx_advertised_credit(&runtime->endpoint,
                                           UARTRUNTIME_APISERVICE_HANDLE) > 0u) {
        return;
    }

    runtime->apiservice_credit_open_attempts++;
    const int32_t result = uartlink_send_credit_update(
        &runtime->endpoint,
        UARTRUNTIME_APISERVICE_HANDLE,
        APISERVICE_RX_CREDIT);
    if (result == UARTLINK_OK) {
        runtime->apiservice_credit_open_successes++;
        return;
    }

    /* A full management reserve is retried by the next bounded event pass. */
    if (result != UARTLINK_ERR_TRANSACTION_BUSY) {
        uartlink_force_fault(&runtime->endpoint);
    }
}

static void runtime_maybe_replenish_apiservice_credit(uartruntime_core_t *runtime)
{
    if (!runtime->apiservice_credit_replenish_pending) {
        return;
    }

    const int32_t result = uartlink_release_rx_slot(
        &runtime->endpoint, UARTRUNTIME_APISERVICE_HANDLE);
    if (result == UARTLINK_OK) {
        runtime->apiservice_credit_replenish_pending = false;
    } else if (result != UARTLINK_ERR_TRANSACTION_BUSY) {
        uartlink_force_fault(&runtime->endpoint);
    }
}

static void runtime_maybe_send_pending_apiservice_response(
    uartruntime_core_t *runtime)
{
    if (!runtime->apiservice_response_pending) {
        return;
    }

    const int32_t result = uartlink_send_normal_frame(
        &runtime->endpoint,
        UARTRUNTIME_APISERVICE_HANDLE,
        runtime->pending_apiservice_response,
        runtime->pending_apiservice_response_len);
    if (result == UARTLINK_OK) {
        runtime->apiservice_response_pending = false;
        runtime->pending_apiservice_response_len = 0u;
        runtime->apiservice_response_waiting_for_tx_ack = true;
    }
}

/* A NOTIFY uses the credit of the API Service like a response, so it is
 * only sent while no response is owed. The Crazyflie releases its slot as soon
 * as it receives it, so a request that arrives meanwhile waits for at most one
 * frame. */
static void runtime_maybe_send_pending_apiservice_notify(
    uartruntime_core_t *runtime)
{
    if (!runtime->apiservice_notify_pending ||
        runtime->apiservice_notify_waiting_for_tx_ack ||
        runtime->apiservice_request_in_progress ||
        runtime->apiservice_response_pending ||
        runtime->apiservice_response_waiting_for_tx_ack ||
        runtime->apiservice_credit_replenish_pending ||
        uartlink_get_state(&runtime->endpoint) != UARTLINK_LINK_ACTIVE ||
        uartlink_get_tx_credit(&runtime->endpoint,
                               UARTRUNTIME_APISERVICE_HANDLE) == 0u) {
        return;
    }

    if (runtime->pending_apiservice_notify_len >
        uartlink_get_negotiated_payload(&runtime->endpoint)) {
        runtime->apiservice_notify_pending = false;
        runtime->apiservice_notify_dropped++;
        apiservice_notify_handler_ready();
        return;
    }

    const int32_t result = uartlink_send_normal_frame(
        &runtime->endpoint,
        UARTRUNTIME_APISERVICE_HANDLE,
        runtime->pending_apiservice_notify,
        runtime->pending_apiservice_notify_len);
    if (result == UARTLINK_OK) {
        runtime->apiservice_notify_pending = false;
        runtime->apiservice_notify_waiting_for_tx_ack = true;
    }
}

static uartlink_rx_action_t runtime_apiservice_rx_callback(
    void *context,
    const uint8_t *request,
    uint16_t request_len)
{
    uartruntime_core_t *runtime = context;
    /* A response that fits in the negotiated payload fits in one Link unit,
     * so the send is never refused because of its size. */
    const uint16_t response_capacity =
        uartlink_get_negotiated_payload(&runtime->endpoint);

    /* With one RX slot, and no credit while a request is in progress, the
     * API Service is always free here. A refusal is a runtime fault. */
    if (runtime->apiservice_request_in_progress ||
        !apiservice_submit_request(request, request_len,
                                       response_capacity)) {
        uartlink_force_fault(&runtime->endpoint);
        return UARTLINK_RX_RETAIN;
    }

    runtime->apiservice_request_in_progress = true;
    runtime->apiservice_request_session_generation =
        uartlink_get_session_generation(&runtime->endpoint);
    /* Keep the RX slot until the response has been sent. */
    return UARTLINK_RX_RETAIN;
}

static void runtime_note_tx_accepted(uartruntime_core_t *runtime,
                                     const uartlink_tx_info_t *info,
                                     uint16_t packet_len)
{
    runtime->tx_bytes += (uint32_t)packet_len;

    if (runtime->apiservice_response_waiting_for_tx_ack &&
        info->kind == UARTLINK_TX_KIND_NORMAL_SERVICE &&
        info->service == UARTRUNTIME_APISERVICE_HANDLE) {
        runtime->apiservice_response_waiting_for_tx_ack = false;
        runtime->apiservice_credit_replenish_pending = true;
    } else if (runtime->apiservice_notify_waiting_for_tx_ack &&
               info->kind == UARTLINK_TX_KIND_NORMAL_SERVICE &&
               info->service == UARTRUNTIME_APISERVICE_HANDLE) {
        /* The NOTIFY is with the transport: the next one can be built. */
        runtime->apiservice_notify_waiting_for_tx_ack = false;
        apiservice_notify_handler_ready();
    }
    if (runtime->console_waiting_for_tx_ack &&
        info->kind == UARTLINK_TX_KIND_NORMAL_SERVICE &&
        info->service == UARTRUNTIME_CONSOLE_HANDLE) {
        const uintptr_t lock_state = consoleservice_lock_spool();
        if (runtime->console_pending_is_loss_marker) {
            consoleservice_commit_spool(runtime->console_spool, 0u, true);
        } else {
            /*
             * Release bytes up to the copied chunk's end. Adding its length
             * could skip data if overflow moved send_position while waiting.
             */
            consoleservice_commit_spool_to_position(
                runtime->console_spool,
                runtime->pending_console_end_position);
        }
        consoleservice_unlock_spool(lock_state);
        runtime_clear_console_session_state(runtime);
    }
}

typedef enum runtime_flush_policy_t {
    RUNTIME_FLUSH_TRY_LEAVE_PENDING,
    RUNTIME_FLUSH_TRY_CANCEL_NORMAL,
} runtime_flush_policy_t;

typedef enum runtime_flush_result_t {
    RUNTIME_FLUSH_DRAINED,
    RUNTIME_FLUSH_BUSY,
    RUNTIME_FLUSH_INVARIANT_FAULT,
} runtime_flush_result_t;

static runtime_flush_result_t runtime_enter_invariant_fault(
    uartruntime_core_t *runtime)
{
    uartlink_force_fault(&runtime->endpoint);
    return RUNTIME_FLUSH_INVARIANT_FAULT;
}

static runtime_flush_result_t runtime_flush_tx(
    uartruntime_core_t *runtime,
    runtime_flush_policy_t policy,
    bool *wrote_packet)
{
    uint8_t packet[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    *wrote_packet = false;

    while (1) {
        size_t packet_len = 0u;
        uartlink_tx_info_t info;
        const int32_t take_result = uartlink_take_tx(
            &runtime->endpoint,
            packet,
            sizeof(packet),
            &packet_len,
            &info);
        if (take_result != UARTLINK_OK) {
            return runtime_enter_invariant_fault(runtime);
        }
        if (packet_len == 0u) {
            return RUNTIME_FLUSH_DRAINED;
        }
        if (packet_len > UINT16_MAX) {
            return runtime_enter_invariant_fault(runtime);
        }
        const uint16_t transport_len = (uint16_t)packet_len;

        if (!runtime->io.write_packet_try(runtime->io.context,
                                          packet,
                                          transport_len)) {
            if (policy == RUNTIME_FLUSH_TRY_CANCEL_NORMAL) {
                if (info.kind != UARTLINK_TX_KIND_NORMAL_SERVICE ||
                    uartlink_cancel_normal_tx(&runtime->endpoint) !=
                        UARTLINK_OK) {
                    return runtime_enter_invariant_fault(runtime);
                }
            }
            return RUNTIME_FLUSH_BUSY;
        }

        if (uartlink_ack_tx(&runtime->endpoint) != UARTLINK_OK) {
            return runtime_enter_invariant_fault(runtime);
        }
        runtime_note_tx_accepted(runtime, &info, transport_len);
        *wrote_packet = true;
    }
}

static void runtime_process_events(uartruntime_core_t *runtime)
{
    /*
     * Each pass consumes bounded state: one RX slot, one pending response, or
     * queued TX packets. Four passes cover API Service request/response/credit
     * and bound Console work. Queue-capacity events continue a console backlog.
     */
    for (uint8_t pass = 0u; pass < 4u; pass++) {
        runtime_sync_link_session(runtime);
        runtime_maybe_send_pending_apiservice_response(runtime);
        runtime_maybe_replenish_apiservice_credit(runtime);
        runtime_maybe_open_apiservice_credit(runtime);
        runtime_maybe_send_pending_apiservice_notify(runtime);
        runtime_maybe_send_console(runtime);
        bool wrote = false;
        const runtime_flush_result_t flush_result = runtime_flush_tx(
            runtime, RUNTIME_FLUSH_TRY_LEAVE_PENDING, &wrote);
        if (flush_result == RUNTIME_FLUSH_INVARIANT_FAULT) {
            return;
        }
        if (!wrote && !runtime->apiservice_credit_replenish_pending) {
            break;
        }
    }
}

int32_t uartruntime_core_init_with_console(uartruntime_core_t *runtime,
                                           const uartruntime_io_t *io,
                                           consoleservice_spool_t *console_spool)
{
    if (runtime == NULL || io == NULL || io->write_packet_try == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    memset(runtime, 0, sizeof(*runtime));
    runtime->io = *io;
    runtime->console_spool = console_spool;

    const uartlink_target_config_t config = {
        .min_link_version = UARTLINK_LINK_VERSION_1,
        .max_link_version = UARTLINK_LINK_VERSION_1,
        .link_mtu = UARTRUNTIME_MAX_PAYLOAD_BYTES,
        .catalog = s_uart_services,
        .service_states = runtime->service_states,
        .service_count = (uint8_t)(sizeof(s_uart_services) /
                                   sizeof(s_uart_services[0])),
    };
    const int32_t result = uartlink_target_init(&runtime->endpoint, &config);
    if (result != UARTLINK_OK) {
        return result;
    }

    const int32_t callback_result = uartlink_set_rx_callback(
        &runtime->endpoint,
        UARTRUNTIME_APISERVICE_HANDLE,
        runtime_apiservice_rx_callback,
        runtime);
    if (callback_result != UARTLINK_OK) {
        return callback_result;
    }

    runtime->observed_link_session_generation =
        uartlink_get_session_generation(&runtime->endpoint);
    return UARTLINK_OK;
}

int32_t uartruntime_core_init(uartruntime_core_t *runtime,
                              const uartruntime_io_t *io)
{
    return uartruntime_core_init_with_console(runtime, io, NULL);
}

int32_t uartruntime_core_send_boot_notice(uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    const int32_t result = uartlink_send_boot_notice(&runtime->endpoint);
    if (result == UARTLINK_OK) {
        runtime_process_events(runtime);
    }
    return result;
}

void uartruntime_core_receive(uartruntime_core_t *runtime,
                              const uint8_t *bytes,
                              uint16_t length)
{
    if (runtime == NULL || (length > 0u && bytes == NULL)) {
        return;
    }

    for (uint16_t i = 0u; i < length; i++) {
        runtime->rx_bytes++;
        (void)uartlink_receive_byte(&runtime->endpoint, bytes[i]);
        runtime_process_events(runtime);
    }
}

void uartruntime_core_process(uartruntime_core_t *runtime)
{
    if (runtime != NULL) {
        runtime_process_events(runtime);
    }
}

static uartruntime_core_tx_result_t runtime_map_normal_send_result(
    uartruntime_core_t *runtime,
    int32_t result)
{
    if (result == UARTLINK_OK) {
        return UARTRUNTIME_CORE_TX_ACCEPTED;
    }
    if (result == UARTLINK_ERR_NO_CREDIT ||
        result == UARTLINK_ERR_NOT_ACTIVE ||
        result == UARTLINK_ERR_LINK_FAULT) {
        return UARTRUNTIME_CORE_TX_NO_CREDIT;
    }
    (void)runtime_enter_invariant_fault(runtime);
    return UARTRUNTIME_CORE_TX_INVARIANT_FAULT;
}

uartruntime_core_tx_result_t uartruntime_core_send_try(
    uartruntime_core_t *runtime,
    uint8_t service,
    const uint8_t *payload,
    uint16_t payload_len)
{
    if (runtime == NULL) {
        return UARTRUNTIME_CORE_TX_INVARIANT_FAULT;
    }
    if (service != UARTRUNTIME_APISERVICE_HANDLE ||
        payload_len > UARTRUNTIME_MAX_PAYLOAD_BYTES ||
        (payload_len > 0u && payload == NULL)) {
        (void)runtime_enter_invariant_fault(runtime);
        return UARTRUNTIME_CORE_TX_INVARIANT_FAULT;
    }
    if (uartlink_get_tx_credit(&runtime->endpoint, service) == 0u) {
        return UARTRUNTIME_CORE_TX_NO_CREDIT;
    }
    bool wrote = false;
    const runtime_flush_result_t preflush_result = runtime_flush_tx(
        runtime, RUNTIME_FLUSH_TRY_LEAVE_PENDING, &wrote);
    if (preflush_result == RUNTIME_FLUSH_BUSY) {
        return UARTRUNTIME_CORE_TX_BUSY;
    }
    if (preflush_result == RUNTIME_FLUSH_INVARIANT_FAULT) {
        return UARTRUNTIME_CORE_TX_INVARIANT_FAULT;
    }

    const int32_t send_result = uartlink_send_normal_frame(
        &runtime->endpoint, service, payload, payload_len);
    const uartruntime_core_tx_result_t mapped =
        runtime_map_normal_send_result(runtime, send_result);
    if (mapped != UARTRUNTIME_CORE_TX_ACCEPTED) {
        return mapped;
    }

    const runtime_flush_result_t flush_result = runtime_flush_tx(
        runtime, RUNTIME_FLUSH_TRY_CANCEL_NORMAL, &wrote);
    if (flush_result == RUNTIME_FLUSH_BUSY) {
        return UARTRUNTIME_CORE_TX_BUSY;
    }
    if (flush_result == RUNTIME_FLUSH_INVARIANT_FAULT) {
        return UARTRUNTIME_CORE_TX_INVARIANT_FAULT;
    }
    return UARTRUNTIME_CORE_TX_ACCEPTED;
}

void uartruntime_core_submit_apiservice_response(uartruntime_core_t *runtime,
                                              const uint8_t *response,
                                              size_t response_len)
{
    if (runtime == NULL) {
        return;
    }
    if (!runtime->apiservice_request_in_progress ||
        response_len > sizeof(runtime->pending_apiservice_response) ||
        (response_len > 0u && response == NULL)) {
        (void)runtime_enter_invariant_fault(runtime);
        return;
    }

    runtime->apiservice_request_in_progress = false;
    if (runtime->apiservice_request_session_generation !=
        uartlink_get_session_generation(&runtime->endpoint)) {
        /* The Link was established again. A SET that completed is still
         * applied; only the answer is lost. The RX slot belonged to the old
         * session, and credit is opened by the next process pass. */
        return;
    }
    if (response_len == 0u) {
        runtime->apiservice_credit_replenish_pending = true;
        return;
    }

    memcpy(runtime->pending_apiservice_response, response, response_len);
    runtime->pending_apiservice_response_len = (uint16_t)response_len;
    runtime->apiservice_response_pending = true;
}

bool uartruntime_core_submit_apiservice_notify(uartruntime_core_t *runtime,
                                            const uint8_t *message,
                                            size_t message_len)
{
    if (runtime == NULL || message == NULL || message_len == 0u) {
        return true;
    }
    if (runtime->apiservice_notify_pending ||
        runtime->apiservice_notify_waiting_for_tx_ack) {
        return false;
    }
    if (message_len > sizeof(runtime->pending_apiservice_notify)) {
        runtime->apiservice_notify_dropped++;
        return true;
    }

    memcpy(runtime->pending_apiservice_notify, message, message_len);
    runtime->pending_apiservice_notify_len = (uint16_t)message_len;
    runtime->apiservice_notify_pending = true;
    return true;
}

void uartruntime_core_note_rx_overflow(uartruntime_core_t *runtime)
{
    if (runtime == NULL) {
        return;
    }

    runtime->rx_overflows++;
    if (uartlink_get_state(&runtime->endpoint) == UARTLINK_LINK_ACTIVE) {
        uartlink_force_fault(&runtime->endpoint);
        runtime_clear_apiservice_session_state(runtime);
        runtime_clear_console_session_state(runtime);
    }
}

uartlink_link_state_t uartruntime_core_get_state(
    const uartruntime_core_t *runtime)
{
    return runtime == NULL ? UARTLINK_LINK_FAULT :
                             uartlink_get_state(&runtime->endpoint);
}

const uartlink_link_counters_t *uartruntime_core_get_counters(
    const uartruntime_core_t *runtime)
{
    return runtime == NULL ? NULL : uartlink_get_counters(&runtime->endpoint);
}

uint32_t uartruntime_core_get_rx_bytes(const uartruntime_core_t *runtime)
{
    return runtime == NULL ? 0u : runtime->rx_bytes;
}

uint32_t uartruntime_core_get_tx_bytes(const uartruntime_core_t *runtime)
{
    return runtime == NULL ? 0u : runtime->tx_bytes;
}

uint32_t uartruntime_core_get_rx_overflows(
    const uartruntime_core_t *runtime)
{
    return runtime == NULL ? 0u : runtime->rx_overflows;
}

uint32_t uartruntime_core_get_apiservice_credit_open_attempts(
    const uartruntime_core_t *runtime)
{
    return runtime == NULL ? 0u : runtime->apiservice_credit_open_attempts;
}

uint32_t uartruntime_core_get_apiservice_credit_open_successes(
    const uartruntime_core_t *runtime)
{
    return runtime == NULL ? 0u : runtime->apiservice_credit_open_successes;
}

uint8_t uartruntime_core_get_apiservice_rx_advertised_credit(
    const uartruntime_core_t *runtime)
{
    return runtime == NULL ? 0u :
        uartlink_get_rx_advertised_credit(&runtime->endpoint,
                                           UARTRUNTIME_APISERVICE_HANDLE);
}

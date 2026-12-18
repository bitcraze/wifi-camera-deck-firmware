#pragma once

#include <stdint.h>

#include "uartlink.h"
#include "consoleservice.h"
#include "uartruntime.h"

/* Atomically accepts a complete packet or returns busy without side effects. */
typedef bool (*uartruntime_write_packet_try_fn)(void *context,
                                                const uint8_t *packet,
                                                uint16_t length);

typedef struct uartruntime_io_t {
    uartruntime_write_packet_try_fn write_packet_try;
    void *context;
} uartruntime_io_t;

typedef enum uartruntime_core_tx_result_t {
    UARTRUNTIME_CORE_TX_ACCEPTED,
    UARTRUNTIME_CORE_TX_NO_CREDIT,
    UARTRUNTIME_CORE_TX_BUSY,
    UARTRUNTIME_CORE_TX_INVARIANT_FAULT,
} uartruntime_core_tx_result_t;

typedef struct uartruntime_core_t {
    uartlink_link_endpoint_t endpoint;
    uartlink_service_state_t service_states[2u];
    uartruntime_io_t io;
    consoleservice_spool_t *console_spool;
    uint8_t pending_console_payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    /* Position immediately after the copied data; used when the queue accepts it. */
    uint64_t pending_console_end_position;
    /* Waiting for local send-queue acceptance, not an acknowledgment from the peer. */
    bool console_waiting_for_tx_ack;
    bool console_pending_is_loss_marker;
    uint32_t rx_bytes;
    uint32_t tx_bytes;
    uint32_t rx_overflows;
    uint32_t apiservice_credit_open_attempts;
    uint32_t apiservice_credit_open_successes;
    uint8_t pending_apiservice_response[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t pending_apiservice_response_len;
    bool apiservice_response_pending;
    bool apiservice_response_waiting_for_tx_ack;
    bool apiservice_credit_replenish_pending;
    /* One NOTIFY from the API Service, sent when no request or response
     * is in progress. It is not tied to a request, so it survives a new Link
     * session. */
    uint8_t pending_apiservice_notify[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t pending_apiservice_notify_len;
    bool apiservice_notify_pending;
    bool apiservice_notify_waiting_for_tx_ack;
    uint32_t apiservice_notify_dropped;
    /* A request is with the API Service, from the hand-over until its
     * response is submitted. It survives a new Link session. */
    bool apiservice_request_in_progress;
    uint16_t apiservice_request_session_generation;
    uint16_t observed_link_session_generation;
} uartruntime_core_t;

int32_t uartruntime_core_init(uartruntime_core_t *runtime,
                              const uartruntime_io_t *io);

int32_t uartruntime_core_init_with_console(uartruntime_core_t *runtime,
                                           const uartruntime_io_t *io,
                                           consoleservice_spool_t *console_spool);

/*
 * Tells the Crazyflie that the deck has (re)started, so that it establishes a
 * new Link session. Call once at boot, after the transport is ready. The notice
 * waits in the Link Management queue while the transport is busy.
 */
int32_t uartruntime_core_send_boot_notice(uartruntime_core_t *runtime);

/* Called from the dedicated UART RX task with an ordered byte span. */
void uartruntime_core_receive(uartruntime_core_t *runtime,
                              const uint8_t *bytes,
                              uint16_t length);

/* Retries deferred protocol TX without waiting for lower-layer capacity. */
void uartruntime_core_process(uartruntime_core_t *runtime);

/* Nonblocking admission returns BUSY without consuming credit. */
uartruntime_core_tx_result_t uartruntime_core_send_try(
    uartruntime_core_t *runtime,
    uint8_t service,
    const uint8_t *payload,
    uint16_t payload_len);

/*
 * Takes the response to the API Service request in progress. It is sent by the
 * next uartruntime_core_process(). A response_len of 0 only releases the RX
 * slot. A response to a request from an older Link session is dropped.
 */
void uartruntime_core_submit_apiservice_response(uartruntime_core_t *runtime,
                                              const uint8_t *response,
                                              size_t response_len);

/*
 * Takes one NOTIFY message from the API Service. Returns false, without
 * taking it, while the previous one has not been handed to the transport;
 * apiservice_notify_handler_ready() is called when it has. A message larger
 * than the negotiated payload is dropped and counted, and true is returned.
 */
bool uartruntime_core_submit_apiservice_notify(uartruntime_core_t *runtime,
                                            const uint8_t *message,
                                            size_t message_len);

/* Records loss of RX stream integrity and faults an Active link. */
void uartruntime_core_note_rx_overflow(uartruntime_core_t *runtime);

uartlink_link_state_t uartruntime_core_get_state(
    const uartruntime_core_t *runtime);

const uartlink_link_counters_t *uartruntime_core_get_counters(
    const uartruntime_core_t *runtime);

uint32_t uartruntime_core_get_rx_bytes(const uartruntime_core_t *runtime);
uint32_t uartruntime_core_get_tx_bytes(const uartruntime_core_t *runtime);
uint32_t uartruntime_core_get_rx_overflows(
    const uartruntime_core_t *runtime);
uint32_t uartruntime_core_get_apiservice_credit_open_attempts(
    const uartruntime_core_t *runtime);
uint32_t uartruntime_core_get_apiservice_credit_open_successes(
    const uartruntime_core_t *runtime);
uint8_t uartruntime_core_get_apiservice_rx_advertised_credit(
    const uartruntime_core_t *runtime);

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UARTRUNTIME_MAX_PAYLOAD_BYTES 85u
#define UARTRUNTIME_APISERVICE_HANDLE 1u

typedef enum uartruntime_tx_result_t {
    UARTRUNTIME_TX_ACCEPTED,
    UARTRUNTIME_TX_NO_CREDIT,
    UARTRUNTIME_TX_BUSY,
} uartruntime_tx_result_t;

/*
 * Initializes the Link endpoint, the locks and the UART transport, creates the
 * console task and registers the console output callback. 0 on success.
 * Set the API Service response and notify handlers before.
 */
int32_t uartruntime_init(void);

/*
 * Task-context only. The service, payload pointer, and length are caller
 * preconditions. NO_CREDIT is the only runtime rejection; this call never
 * returns BUSY and otherwise waits until the complete packet is accepted.
 */
uartruntime_tx_result_t uartruntime_send_wait(uint8_t service,
                                              const uint8_t *payload,
                                              uint16_t payload_len);

/*
 * Task-context only. Returns BUSY without consuming credit when immediate
 * admission is unavailable.
 */
uartruntime_tx_result_t uartruntime_send_try(uint8_t service,
                                             const uint8_t *payload,
                                             uint16_t payload_len);

/*
 * Task-context only. The response handler of the API Service. The API Service
 * task should call it once for every request that
 * apiservice_submit_request() accepts.A response_len of 0 sends nothing
 * and only releases the RX slot. A response to a request from an older Link
 * session is dropped.
 */
void uartruntime_submit_apiservice_response(const uint8_t *response,
                                         size_t response_len);

/*
 * Task-context only. The notify handler of the API Service: takes one
 * NOTIFY message, or returns false while the previous one is not sent yet.
 */
bool uartruntime_submit_apiservice_notify(const uint8_t *message,
                                       size_t message_len);

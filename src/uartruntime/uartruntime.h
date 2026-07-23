#pragma once

#include <stdint.h>

#define UARTRUNTIME_MAX_PAYLOAD_BYTES 64u
#define UARTRUNTIME_CONTROL_SERVICE_HANDLE 1u

typedef enum uartruntime_tx_result_t {
    UARTRUNTIME_TX_ACCEPTED,
    UARTRUNTIME_TX_NO_CREDIT,
    UARTRUNTIME_TX_BUSY,
} uartruntime_tx_result_t;

int32_t uartruntime_init(void);
void uartruntime_start(void);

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

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define UARTTRANSPORT_MAX_PACKET_BYTES 72u

typedef enum uarttransport_rx_fault_t {
    UARTTRANSPORT_RX_FAULT_OVERFLOW,
    UARTTRANSPORT_RX_FAULT_PARITY,
    UARTTRANSPORT_RX_FAULT_FRAMING,
} uarttransport_rx_fault_t;

/* Runs in the dedicated UART RX task. The byte view is borrowed until return. */
typedef void (*uarttransport_rx_bytes_fn)(void *context,
                                          const uint8_t *bytes,
                                          uint16_t length);

/* Runs in the dedicated UART RX task and must not block. */
typedef void (*uarttransport_rx_fault_fn)(void *context,
                                          uarttransport_rx_fault_t fault);

typedef struct uarttransport_config_t {
    const char *device_name;
    uint32_t baudrate;
    uarttransport_rx_bytes_fn receive;
    uarttransport_rx_fault_fn receive_fault;
    void *context;
} uarttransport_config_t;

/* Initializes static state and the UART peripheral. Creates no RTOS objects. */
int32_t uarttransport_init(const uarttransport_config_t *config);

/*
 * Creates the dedicated tasks and queue. TX remains gated until the RX task
 * has installed and enabled the shared UART ISR.
 */
void uarttransport_start(void);

/*
 * Copies one complete packet into transport-owned storage. Task context only.
 * This operation waits forever for capacity and has no runtime failure result.
 */
void uarttransport_send_wait(const uint8_t *packet, uint16_t length);

/* Task context only. The complete result set is accepted (true) or busy. */
bool uarttransport_send_try(const uint8_t *packet, uint16_t length);

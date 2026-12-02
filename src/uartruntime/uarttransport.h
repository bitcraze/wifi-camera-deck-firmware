#pragma once

#include <stdbool.h>
#include <stdint.h>

#define UARTTRANSPORT_MAX_PACKET_BYTES 93u
#define UARTTRANSPORT_TX_QUEUE_SLOTS 4u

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

/* Runs in the dedicated UART TX task and must not block. */
typedef void (*uarttransport_tx_ready_fn)(void *context);

/* Callers must zero-initialize a slot before its first reservation. */
typedef struct uarttransport_tx_slot_t {
    bool reserved;
} uarttransport_tx_slot_t;

typedef struct uarttransport_config_t {
    const char *device_name;
    uint32_t baudrate;
    uarttransport_rx_bytes_fn receive;
    uarttransport_rx_fault_fn receive_fault;
    uarttransport_tx_ready_fn transmit_ready;
    void *context;
} uarttransport_config_t;

/*
 * Initializes static state and the UART peripheral, and creates the TX queue,
 * the TX slot semaphore and the dedicated TX and RX tasks. TX remains gated
 * until the RX task has installed and enabled the shared UART ISR. Returns 0,
 * or -1 on an invalid config or if a device or RTOS object is missing.
 */
int32_t uarttransport_init(const uarttransport_config_t *config);

/* Reserves one queue slot, waiting forever until capacity is available. */
void uarttransport_wait_tx_slot(uarttransport_tx_slot_t *slot);

/* Reserves one queue slot immediately or returns busy. */
bool uarttransport_try_tx_slot(uarttransport_tx_slot_t *slot);

/* Copies a complete packet into a previously reserved queue slot. */
void uarttransport_send_tx_slot(uarttransport_tx_slot_t *slot,
                                const uint8_t *packet,
                                uint16_t length);

/* Returns an unused reservation to the queue. */
void uarttransport_release_tx_slot(uarttransport_tx_slot_t *slot);

/*
 * Copies one complete packet into transport-owned storage. Task context only.
 * This operation waits forever for capacity and has no runtime failure result.
 */
void uarttransport_send_wait(const uint8_t *packet, uint16_t length);

/* Task context only. The complete result set is accepted (true) or busy. */
bool uarttransport_send_try(const uint8_t *packet, uint16_t length);

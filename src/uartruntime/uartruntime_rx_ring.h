#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct uartruntime_rx_ring_t {
    uint8_t *storage;
    uint16_t capacity;
    volatile uint16_t head;
    volatile uint16_t tail;
    volatile uint32_t overflows;
} uartruntime_rx_ring_t;

void uartruntime_rx_ring_init(uartruntime_rx_ring_t *ring,
                              uint8_t *storage,
                              size_t capacity);

bool uartruntime_rx_ring_push(uartruntime_rx_ring_t *ring, uint8_t byte);

bool uartruntime_rx_ring_pop(uartruntime_rx_ring_t *ring, uint8_t *byte);

void uartruntime_rx_ring_note_overflow(uartruntime_rx_ring_t *ring);

uint32_t uartruntime_rx_ring_get_overflows(const uartruntime_rx_ring_t *ring);

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct uarttransport_rx_ring_t {
    uint8_t *storage;
    uint16_t capacity;
    volatile uint16_t head;
    volatile uint16_t tail;
    volatile uint32_t overflows;
} uarttransport_rx_ring_t;

void uarttransport_rx_ring_init(uarttransport_rx_ring_t *ring,
                                uint8_t *storage,
                                size_t capacity);

bool uarttransport_rx_ring_push(uarttransport_rx_ring_t *ring, uint8_t byte);
bool uarttransport_rx_ring_pop(uarttransport_rx_ring_t *ring, uint8_t *byte);
void uarttransport_rx_ring_note_overflow(uarttransport_rx_ring_t *ring);
uint32_t uarttransport_rx_ring_get_overflows(
    const uarttransport_rx_ring_t *ring);

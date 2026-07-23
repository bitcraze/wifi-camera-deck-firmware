#include "uarttransport_rx_ring.h"

#include <string.h>

void uarttransport_rx_ring_init(uarttransport_rx_ring_t *ring,
                                uint8_t *storage,
                                size_t capacity)
{
    if (ring == NULL) {
        return;
    }

    memset(ring, 0, sizeof(*ring));
    if (storage == NULL || capacity < 2u || capacity > UINT16_MAX) {
        return;
    }

    ring->storage = storage;
    ring->capacity = (uint16_t)capacity;
}

bool uarttransport_rx_ring_push(uarttransport_rx_ring_t *ring, uint8_t byte)
{
    if (ring == NULL || ring->storage == NULL || ring->capacity < 2u) {
        return false;
    }

    const uint16_t next = (uint16_t)((ring->head + 1u) % ring->capacity);
    if (next == ring->tail) {
        ring->overflows++;
        return false;
    }

    ring->storage[ring->head] = byte;
    ring->head = next;
    return true;
}

bool uarttransport_rx_ring_pop(uarttransport_rx_ring_t *ring, uint8_t *byte)
{
    if (ring == NULL || byte == NULL || ring->storage == NULL ||
        ring->capacity < 2u) {
        return false;
    }

    if (ring->tail == ring->head) {
        return false;
    }

    *byte = ring->storage[ring->tail];
    ring->tail = (uint16_t)((ring->tail + 1u) % ring->capacity);
    return true;
}

void uarttransport_rx_ring_note_overflow(uarttransport_rx_ring_t *ring)
{
    if (ring != NULL) {
        ring->overflows++;
    }
}

uint32_t uarttransport_rx_ring_get_overflows(
    const uarttransport_rx_ring_t *ring)
{
    return ring == NULL ? 0u : ring->overflows;
}

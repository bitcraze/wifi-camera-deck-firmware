#pragma once

#include "uartlink_frame.h"
#include "uartlink_initiator_fixture.h"
#include "uartruntime_core.h"

/* Shared helpers for tests that run the real uartruntime_core against the
 * Initiator fixture, with a fake transport in between. */

#define FAKE_TX_PACKETS 16u

typedef struct fake_transport_t {
    uint8_t packets[FAKE_TX_PACKETS][UARTLINK_FRAME_MAX_ENCODED_SIZE];
    uint16_t lengths[FAKE_TX_PACKETS];
    uint16_t count;
    bool try_busy;
} fake_transport_t;

uartruntime_io_t fake_io(fake_transport_t *transport);

void deliver_packet(uartlink_initiator_fixture_t *fixture,
                    fake_transport_t *transport,
                    uint16_t packet);
void deliver_all(uartlink_initiator_fixture_t *fixture,
                 fake_transport_t *transport);
void receive_frame(uartruntime_core_t *runtime,
                   const uint8_t *frame,
                   size_t frame_len);

/* Establish the Link, discover and bind bitcraze.api. Returns its handle. */
uint8_t establish_and_discover_apiservice(uartlink_initiator_fixture_t *fixture,
                                       uartruntime_core_t *runtime,
                                       fake_transport_t *transport);
/* The same, with the Link MTU that the Initiator offers. */
uint8_t establish_and_discover_apiservice_with_mtu(
    uartlink_initiator_fixture_t *fixture,
    uartruntime_core_t *runtime,
    fake_transport_t *transport,
    uint16_t max_link_mtu);

void grant_target_tx_credit(uartlink_initiator_fixture_t *fixture,
                            uartruntime_core_t *runtime,
                            uint8_t service,
                            uint8_t credit);

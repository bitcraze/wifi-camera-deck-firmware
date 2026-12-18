# Camera Deck UART profile

This profile specializes the transport-independent [Common Link
protocol](common/link.md) and its [UART binding](common/uart-binding.md) for the
Camera Deck.

## Static link configuration

- Crazyflie is the Initiator; Camera Deck is the Target.
- Bootstrap Frame Version is `1` and Bootstrap payload MTU is 8 bytes.
- The only supported Active Link Version is `1`.
- The Camera Deck requires and selects a Link MTU of 85 bytes, which is
  sufficient for Link Management and every service advertised by this profile.
  85 bytes fit the longest API Service request, a SET of `network.hostname`
  with a 63-byte hostname (84 bytes).
- An establishment offer with no common version is rejected before considering
  its MTU. An offer for v1 below 85 bytes is rejected as `MTU_TOO_SMALL`.

The firmware treats this configuration as static application data. Invalid
catalog or Link configuration fails Target initialization, propagates through
the UART runtime, is logged in `main`, and fail-stops before the dedicated UART
tasks and interrupts are started.

## Service Catalog

The Camera Deck owns an immutable catalog for the firmware lifetime. It
currently contains `bitcraze.api` 0.0 and `bitcraze.console` 1.0. The
Target implementation currently allocates handles 1 and 2 respectively, but
these values are opaque and must not be treated as profile-known bindings.

Crazyflie must discover the current `bitcraze.api` handle from the Service
Descriptor during every Link session before binding the API Service. The Camera Deck
does not activate services and does not record which descriptors the Initiator
queried.

Crazyflie discovers `bitcraze.console` by its service identifier and a compatible
major version. Console output travels from the Camera Deck to the Crazyflie.
It starts with zero credit: the deck must wait for permission to send a frame.
Crazyflie grants credit for its one receive slot only when the downstream
consumer is enabled and ready. See [Console Service](common/console-service.md).

The API Service is usable immediately after Link Establishment, subject to
Frame-Slot Credit. Normal-service credit starts at zero after every accepted
establishment. The Target advertises its one API Service RX slot in direct response
to establishment, after the reply has been accepted by the UART TX queue. If an
API Service request from the previous session is still being handled, the Target
advertises the slot only after that request has completed; its response is
dropped.

API Service RX is dispatched synchronously on the dedicated UART RX task. The
callback must not block and the packet payload is borrowed only for the call.
The callback copies the request and hands it to the API Service task.
The API Service retains its single RX slot while the request is handled and its
response is pending, and releases it after the response has been accepted for
ordered transmission.

Task-originated normal-service TX uses the UART runtime interface. Its blocking
form returns only accepted or no credit; its nonblocking form may also return
busy when immediate admission is unavailable. Busy admission has no packet or
credit side effect. Invalid service handles and payloads are caller contract
violations rather than runtime send results.
Queue-capacity waits occur before the runtime enters serialized Link state.
RX-originated responses and credit updates use nonblocking admission and are
retried when the dedicated TX task frees capacity.

## Startup and recovery

The Initiator chooses timeouts for establishment, catalog queries, compatible
API Service binding, and initial API Service credit. Catalog enumeration may otherwise
be partial, but this profile requires the descriptor query needed to discover
and bind `bitcraze.api` in every Link session. A missing peer or an
establishment rejection is an Inactive-state startup failure, not a Link Fault.

A valid `ESTABLISH` received while Active replaces the session and resets all
credit and per-session runtime state without changing the catalog. A Target
`BOOT_NOTICE` is accepted in Inactive or Active and returns the peers to
Inactive. Link Fault still requires external recovery.

The Target sends `BOOT_NOTICE` once each time it starts. An Initiator that
still holds a session from before a Target restart, for example after a deck
watchdog reset, then establishes a new session instead of waiting on a
Target that no longer knows it.

## API Service protocol boundary

The [API Service document](common/apiservice.md) is Draft and outside
this link-readiness change. This profile does not define an API Service specific MTU, fragmentation, or
chunking scheme. The Link never fragments; if a service later needs a logical
payload larger than 85 bytes, its Service Contract must define the required
fragmentation, chunking, and reassembly.

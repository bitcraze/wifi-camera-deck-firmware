# Camera Deck UART profile

This profile specializes the transport-independent [Common Link
protocol](common/link.md) and its [UART binding](common/uart-binding.md) for the
Camera Deck.

## Static link configuration

- Crazyflie is the Initiator; Camera Deck is the Target.
- Bootstrap Frame Version is `1` and Bootstrap payload MTU is 8 bytes.
- The only supported Active Link Version is `1`.
- The Camera Deck requires and selects a Link MTU of 64 bytes, which is
  sufficient for Link Management and every service advertised by this profile.
- An establishment offer with no common version is rejected before considering
  its MTU. An offer for v1 below 64 bytes is rejected as `MTU_TOO_SMALL`.

The firmware treats this configuration as static application data. Invalid
catalog or Link configuration fails Target initialization, propagates through
the UART runtime, is logged in `main`, and fail-stops before the runtime task is
started.

## Service Catalog

The Camera Deck owns an immutable catalog for the firmware lifetime. It
currently contains `bitcraze.control`. The Target implementation currently
allocates handle value `1`, but that value is opaque, session-scoped, and is
not a profile-known or well-known Control binding.

Crazyflie must discover the current `bitcraze.control` handle from the Service
Descriptor during every Link session before binding Control. The Camera Deck
does not activate services and does not record which descriptors the Initiator
queried.

The Control service is usable immediately after Link Establishment, subject to
Frame-Slot Credit. Normal-service credit starts at zero after every accepted
establishment. The Target retries advertising its one Control RX slot while
Active until the update is queued successfully.

## Startup and recovery

The Initiator chooses timeouts for establishment, catalog queries, compatible
Control binding, and initial Control credit. Catalog enumeration may otherwise
be partial, but this profile requires the descriptor query needed to discover
and bind `bitcraze.control` in every Link session. A missing peer or an
establishment rejection is an Inactive-state startup failure, not a Link Fault.

A valid `ESTABLISH` received while Active replaces the session and resets all
credit and per-session runtime state without changing the catalog. A Target
`BOOT_NOTICE` is accepted in Inactive or Active and returns the peers to
Inactive. Link Fault still requires external recovery.

## Control protocol boundary

The [Control Service document](common/control-service.md) is Draft and outside
this link-readiness change. This profile does not define a Control-specific MTU, fragmentation, or
chunking scheme. The Link never fragments; if a service later needs a logical
payload larger than 64 bytes, its Service Contract must define the required
fragmentation, chunking, and reassembly.

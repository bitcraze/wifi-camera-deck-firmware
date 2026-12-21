# Common Link protocol

This document defines the transport-independent point-to-point Link model: Link
Establishment, session lifecycle, Link Management, the pull-based Service
Catalog, opaque session handles, Frame-Slot Credit, MTU responsibility, and
Link Fault. Service payload contracts and transport bindings are specified
separately.

## Roles

- **Initiator** starts Link Establishment and issues Service Discovery queries.
- **Target** owns the Service Catalog and answers Initiator requests.

Product profiles assign the roles.

## Transport binding contract

The Link model exchanges complete Link units containing a Link Version, service
handle, payload length, and payload. Service handle `0` is permanently reserved
for Link Management. Normal-service payloads are opaque to the Link.

A transport binding must deliver every successfully submitted complete Link
unit exactly once and in order, or report a fault. A transport binding's local
TX failure may force Link Fault from any initialized Link state when the
transmission outcome is ambiguous. This binding failure is distinct from the
pre-Active versus Active handling of peer traffic and protocol/content
violations. The Link model does not recover transparent loss, duplication, or
reordering and does not provide retransmission. Transport-specific framing,
integrity checks, buffering, and resynchronization belong to the binding.

The permanent Bootstrap Link Version is `1`. Bootstrap traffic has an
eight-byte payload MTU. `ESTABLISH`, `ESTABLISH_REPLY`, and Target-to-Initiator
`BOOT_NOTICE` are recognized while the Link is Inactive or Active. Once a
session is Active, the selected Link Version and Link MTU apply equally to
normal services and Link Management.

## Link states

```text
Inactive -- accepted ESTABLISH --------------------> Active
Inactive <-- rejection or BOOT_NOTICE -------------- Active
Inactive -- ambiguous local binding TX failure ---> Link Fault
Active   -- protocol/content violation ------------> Link Fault
Active   -- ambiguous local binding TX failure ---> Link Fault
Link Fault -- external recovery ------------------> Inactive
```

### Inactive

No Active session exists. Bootstrap establishment and Target boot notice are
legal. Normal-service traffic is rejected. A timeout, establishment rejection,
or peer protocol/content violation leaves the Link Inactive and is not a Link
Fault. An ambiguous local transport-binding TX failure remains the explicit
exception and may force Link Fault from Inactive.

### Active

The peers have selected a Link Version and Link MTU. Every catalog service is
immediately usable subject to a valid handle, the selected MTU, and existing
Frame-Slot Credit. Descriptor access is never an activation step.

Corruption reported by the transport binding, an oversized Link unit, an
unknown service handle, traffic without credit, malformed Active-state Link
Management, or an out-of-range descriptor ordinal enters Link Fault.

### Link Fault

The endpoint cannot safely continue. Link Fault normally records an Active
contract violation; an ambiguous local transport-binding TX failure may also
enter it from any initialized state. V1 has no in-band recovery from Link
Fault; external recovery must return the endpoint to Inactive.

## Link Management operations

Every Link Management payload starts with `op:u8, transaction_id:u8`.
All multi-byte integer fields in Link Management payloads are little-endian.

```text
0x01 ESTABLISH               Initiator -> Target
0x02 ESTABLISH_REPLY         Target -> Initiator
0x03 GET_SERVICE_COUNT       Initiator -> Target
0x04 SERVICE_COUNT           Target -> Initiator
0x05 GET_SERVICE_DESCRIPTOR  Initiator -> Target
0x06 SERVICE_DESCRIPTOR      Target -> Initiator
0x07 BOOT_NOTICE             Target -> Initiator
0x08 CREDIT_UPDATE           either direction
```

Only one acknowledged management transaction may be in flight.
Establishment, count, and descriptor request/reply pairs are acknowledged
transactions. Except for `ESTABLISH`, an additional acknowledged request
received while the Target's reply is pending violates this invariant,
regardless of operation, transaction ID, or body. `ESTABLISH` is the
Initiator-to-Target session-reset exception: it may preempt pending
acknowledged management state from the old session. A transaction ID
correlates one request with its reply; it is not an idempotency or
retransmission key. `BOOT_NOTICE` and `CREDIT_UPDATE` are one-way and use
transaction ID zero.

### Link Establishment

```text
ESTABLISH:
  min_link_version:u8
  max_link_version:u8
  max_link_mtu:u16

ESTABLISH_REPLY:
  status:u8
  link_version:u8
  link_mtu:u16
```

All fields fit the permanent eight-byte Bootstrap payload MTU. Status values
are:

```text
0x00 ACCEPTED
0x01 MTU_TOO_SMALL
0x02 NO_COMMON_LINK_VERSION
other nonzero values: forward-compatible rejection
```

The Target checks version compatibility before MTU compatibility and selects
the highest common Link Version. On `NO_COMMON_LINK_VERSION`, it reports the
Target-supported version nearest the Initiator range and the MTU required for
that version. On `MTU_TOO_SMALL`, it reports the highest common version and the
Target-required MTU. An Initiator treats every unknown nonzero status as a
rejection.

Every valid `ESTABLISH`, including one received while Active or while an
old-session acknowledged reply is pending, invalidates the previous session.
It discards pending old-session management state before queuing the new
establishment reply. Acceptance creates a fresh Active session. Rejection
leaves both peers Inactive. Session reset clears credits, pending
normal-service units, partial discovery results, and peer-local Service
Bindings. It does not change the Target's immutable Service Catalog or reset
application state.

Active Link v1 permits payload MTUs from 31 through 65535 bytes. The lower
bound is the maximum encoded v1 Service Descriptor. A product profile may
require one fixed value within that range.

The Target must select a Link MTU sufficient for Link Management and every
service it advertises. The Link does not fragment. If a service needs to
transfer a logical payload larger than the selected Link MTU, that Service
Contract owns any required fragmentation, chunking, and reassembly.

### Service Discovery

Establishment completes before discovery. Discovery consists of independent,
read-only acknowledged transactions and never changes Target service or
session state.

```text
GET_SERVICE_COUNT:
  no body

SERVICE_COUNT:
  service_count:u8
  tlvs[]: type:u8, length:u8, value[length]

GET_SERVICE_DESCRIPTOR:
  ordinal:u8

SERVICE_DESCRIPTOR:
  ordinal:u8
  handle:u8
  major:u8
  minor:u8
  contract_id_length:u8
  contract_id[contract_id_length]
```

`SERVICE_COUNT` may append zero or more TLVs up to the selected Link MTU.
Unknown well-formed TLVs are ignored. A truncated TLV header or value is
malformed Active-state management traffic and enters Link Fault.

A Service Descriptor carries at most 24 Contract ID bytes, so its maximum
payload is 31 bytes including operation and transaction ID. An ordinal outside
`[0, service_count)` is malformed Active-state management traffic and enters
Link Fault. After each preceding transaction completes, Initiators may issue
successive descriptor requests for any valid ordinals, including the same
ordinal, a partial selection, or an order unrelated to catalog ordinal order.

## Service Catalog and Service Binding

The Target-owned Service Catalog is immutable throughout an Active session.
Its ordinals are stable for that session but carry no ordering semantics. It
may be empty and contains at most 255 entries.

Descriptor rules:

- `handle` is a unique opaque value in `[1, 255]`; service `0` is excluded.
- A handle is valid only for the current Link session. Peers must not assign
  well-known meaning to any handle value.
- `contract_id_length` is in `[1, 24]` and the ID is not NUL-terminated.
- Contract IDs use `segment("." segment)*`, where a segment matches
  `[a-z0-9][a-z0-9_]*`.
- By convention, a Contract ID of one segment, such as `api`, names a service
  shared by Bitcraze products, and a service that belongs to one product has
  the product's name as its first segment. The convention is not checked.
- Duplicate Contract IDs are valid because a Contract ID identifies a payload
  contract, not a service instance. Peer binding policy is outside the Link
  contract.
- `major >= 1` identifies a stable contract; `0.0` is an experimental marker.
  A nonzero minor version with major zero is invalid.
- Major changes are incompatible; minor changes are backwards-compatible.

Service Binding is peer-local and session-scoped. An Initiator queries
Descriptors and may bind by Contract ID and compatible version. A valid
credited service unit is legal even if the receiver did not query that
service's descriptor, but no handle remains known across sessions.

A Service Contract may carry another service's current-session handle in its
own payload. Such behavior and all instance selection policy are service-level
concerns, not Link behavior.

Service-specific payload capacities, compatibility rules, and any chunking or
reassembly belong to the Service Contract. They are not descriptor fields.

### Boot Notice

A Target may send `BOOT_NOTICE` while Inactive or Active, and an Initiator may
receive it in either state. Target sending or Initiator receiving it
invalidates that peer's old session and returns it to Inactive. It does not
reboot the other peer or reset application state. Initiator-to-Target
`BOOT_NOTICE` is invalid management traffic.

## Frame-Slot Credit

Software backpressure remains per-service and per-direction:

- one credit permits one complete normal-service Link unit;
- the sender consumes one credit per transmitted unit;
- the receiver advertises absolute available unit slots with
  `CREDIT_UPDATE(handle, available_credit)`;
- credit is initially zero after each establishment;
- valid credit is `[0, 127]`, with bit 7 reserved;
- advertised credit cannot be reduced except by receiving units or resetting
  the session;
- a receiver never advertises more credit than it has free service RX slots.

Link Management does not consume normal-service credit and uses reserved
transport capacity so lifecycle and credit updates cannot deadlock. A service
that accepts a credited unit owns when to process it and release its RX slot;
the existing per-service RX-slot policy is unchanged.

## Errors and payload limits

Before Active, malformed or incompatible establishment and normal-service
traffic are rejected without creating Link Fault. While Active, peer traffic
or content violations including version/length errors, unknown service
handles, missing credit, malformed management payloads or TLVs, invalid
descriptor ordinals, and mandatory management failures enter Link Fault.
Separately, an ambiguous local transport-binding TX failure may force Link
Fault from any initialized state.

The Link never fragments. The selected Link MTU bounds all Active payloads.
Service Contracts define any smaller service-specific capacity and any
fragmentation, chunking, or reassembly needed for larger logical payloads.

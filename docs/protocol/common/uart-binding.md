# UART binding for the Common Link protocol

This document binds the transport-independent [Common Link protocol](link.md)
to an ordered UART byte stream. It defines the UART byte envelope, CRC,
packet encoding, byte-stream parsing, resynchronization, and delivery contract.

## Preconditions and UART configuration

The binding assumes an already working bidirectional 8-bit UART byte link.
Baud rate, parity, stop bits, and any hardware flow-control choice are
configured out of band. Link Establishment neither discovers nor negotiates
UART parameters.

## UART packet envelope

Each complete Link unit is encoded as one UART packet:

```text
magic[2]             0xbc 0xcd
frame_version:u8
service:u8
payload_length:u16   little-endian
payload[payload_length]
crc16:u16            little-endian
```

CRC-16/CCITT-FALSE covers `frame_version` through the payload, uses initial
value `0xffff` and polynomial `0x1021`, and excludes the magic bytes.

`frame_version` carries the Bootstrap or selected Active Link Version.
`service` carries the Link service handle, and `payload_length` carries the
complete Link payload length. Multi-byte fields are little-endian. One UART
packet contains exactly one complete Link unit; the binding does not split or
combine Link units.

## Bootstrap and Active packet limits

While the Link is Inactive, the parser accepts Bootstrap Frame Version `1` and
a payload length at most eight bytes. While Active, it accepts the selected
Link Version and a payload length at most the selected Link MTU. These limits
apply to Link Management and normal services equally.

The Camera Deck implementation is intentionally bounded to 256 payload bytes
even though Link v1 can represent larger values. Product profiles select a
value supported by both the protocol and implementation.

## Byte-stream parsing and resynchronization

The receiver scans for magic `0xbc 0xcd`, then reads the fixed header, declared
payload, and CRC. Bytes before magic are discarded. If a candidate packet has
an invalid version, length, or CRC, the parser reports the error and resumes
searching for magic; a magic prefix at the end of the rejected candidate may
be retained for resynchronization.

Before an Active session, rejected incoming packets and peer framing/content
violations do not create Link Fault. During an Active session, a synchronized
packet with invalid version, oversized length, or invalid CRC violates the
binding and enters Link Fault as defined by the Common Link protocol.

## Delivery and buffering contract

The UART binding presents successfully decoded complete Link units to the Link
model exactly once and in byte-stream order. RX delivery is synchronous on the
dedicated UART RX task. A service callback receives a borrowed complete-packet
view which is valid only until the callback returns. The callback must not
block. It either releases its advertised RX slot on return or retains the slot
until the service explicitly releases it.

TX uses a bounded queue of complete encoded packets. A blocking submitter waits
forever for one queue slot. A nonblocking submitter either atomically queues the
complete packet or reports `BUSY`; it never partially accepts a packet.
Blocking Link admission reserves transport capacity before entering the
serialized Link state, so waiting for queue space cannot delay RX dispatch.
Only one blocking reservation may be outstanding, and the queue retains enough
unreserved capacity for all Link Management and service-response state.

Normal-service admission sits one layer above that token-blind queue. It first
proves and reserves one Frame-Slot Credit. With no credit it reports
`NO_CREDIT` without touching the transport. With credit, blocking admission
waits until accepted and has no other runtime failure result. Nonblocking
admission may additionally report `BUSY`; that outcome neither accepts a packet
nor consumes credit.

Acceptance transfers ownership to the binding. The binding emits every
accepted packet exactly once and in queue order. Queue capacity, FIFO-interrupt
feeding, and optional DMA are internal implementation choices and cannot
create a later per-packet failure result. A hardware or implementation fault
which prevents forward progress is a system fail-stop/watchdog condition, not
an ambiguous Link TX result and not a retry signal to the caller.

Link Management has reserved Link-layer capacity independent of normal-service
Frame-Slot Credit, so normal traffic cannot prevent establishment, boot notice,
or credit updates from being formed. Once admitted, every packet uses one
bounded ordered transport queue. Management may wait behind already accepted
packets but cannot be starved because the dedicated TX task drains that queue.
Freeing a queue slot also triggers a nonblocking retry of deferred Link TX.
This ordering makes an establishment reply a barrier after any old-session
packet already accepted by the transport.

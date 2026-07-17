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
binding and enters Link Fault as defined by the Common Link protocol. These RX
rules do not limit the ambiguous local TX-failure exception below.

## Delivery and buffering contract

The UART binding presents successfully decoded complete Link units to the Link
model exactly once and in byte-stream order. A complete unit accepted for UART
transmission is written once and in order, or the binding reports a fault; it
must not silently duplicate, reorder, or discard it. The Link model does not
provide retransmission recovery.

The synchronous runtime writer is the sole UART TX owner. Its callback result
means:

- `true`: the complete unit finished local UART transmission;
- `false`: the transmission outcome is unknown because zero, some, or all bytes
  may have been queued or transmitted.

A `false` result increments UART TX-failure diagnostics, forces Link Fault
from any initialized state (including Inactive/bootstrap operation), discards
the taken unit, and fail-stops transmission until external recovery. The
binding must never retry that unit.

Link Management has reserved transport capacity independent of normal-service
Frame-Slot Credit so establishment, boot notice, and credit updates cannot
become blocked behind normal-service traffic. UART buffering policy is an
implementation concern, but it must preserve the Link ordering and fault
contract above.

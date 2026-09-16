# Console Service 1.0

The Console Service carries an ordered, best-effort console byte stream over a
Common Link normal-service frame. Its Service Contract is
`bitcraze.console`, version 1.0. The numeric handle is discovered from the
session catalog and must not be treated as a well-known value.

## Wire contract

Version 1.0 is Target-to-Initiator only. Every normal frame payload is the next
contiguous chunk of the stream:

```text
Console payload = 0..negotiated Link MTU bytes
```

The stream is canonically UTF-8, but the service transports bytes rather than
code points. A UTF-8 code point may span frames and invalid UTF-8 may be
present. Receivers that display the stream must therefore use an incremental,
loss-tolerant decoder. Frame boundaries do not imply lines or records.

The service does not define CRTP packet sizes, source IDs, or enable commands.
Those belong to an adapter above Common Link and must not constrain this wire
contract.

## Retention and loss

The producer retains console output in a bounded circular spool. It has a
monotonic write position and send position whose lifetime is the Target
firmware boot, not a Link session. Re-establishment therefore resumes with the
oldest byte not yet accepted by the local transport; it never replays bytes
already accepted in an earlier Link session.

When the spool is full, new output overwrites the oldest unsent bytes. This is
the service's only intentional drop point. One synthesized
`[console data lost]` marker precedes retained data for a continuous overflow
episode. Further overwrites do not generate more markers until the sender has
fully caught up, which prevents marker oscillation during slow start.

The sender advances its send position only after the complete encoded frame
is copied into the local transport queue, transferring ownership atomically.
A full queue leaves the item retained for retry. Acceptance does not confirm
physical transmission or remote receipt. A later UART hardware failure halts
the system; accepted bytes are not restored to the spool. Frame-Slot Credit controls
whether another frame may be formed. Loss or congestion in a downstream
transport is propagated by withholding Console receive credit rather than by
silently discarding an accepted Console frame.

## Camera Deck implementation profile

For the module responsibilities, spool state, locking, and transmission
lifecycle, see the [implementation overview](../../console-implementation.md).

The canonical stdout sink is always active, independently of the optional
connector UART2 mirror. It starts with a 4 KiB on-chip spool before board and
PSRAM initialization, then migrates retained bytes and positions into a
256 KiB PSRAM spool. If PSRAM allocation fails, the early spool remains active.

The history is best effort rather than a guarantee of complete output since
startup. Resetting the Camera Deck clears it. Resetting or disconnecting only
the Initiator does not.

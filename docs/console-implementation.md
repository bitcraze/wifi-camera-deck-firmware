# Camera Deck console implementation

The [Console Service specification](protocol/common/console-service.md) defines
the externally visible stream and retention policy. This document explains how
the Camera Deck implements it in `consoleservice` and `uartruntime`.

## Capture and ownership

```text
SDK stdout -> qcc74x_console_write() -> retained circular spool
                                           |
                                    peek into TX buffer
                                           |
                                    UART runtime / Link
                                           |
                                    transport queue acceptance
                                           |
                                    commit spool position
```

The SDK patch routes console output to `qcc74x_console_write()`. Its strong
application override appends bytes to the spool. The optional UART2 mirror is
independent of this capture path.

`main()` initializes a static 4 KiB buffer before `board_init()`, so board
initialization output can be retained. After the board initializes the allocator,
the application allocates a 256 KiB PSRAM buffer and migrates the retained bytes.
Migration preserves byte positions and loss state; if allocation fails, the
early buffer remains usable. The spool and its storage live for the firmware
boot. Establishing a new Link session clears only the runtime's pending-frame
state, not retained console output.

The spool functions operate on caller-owned storage and do not lock internally.
The SDK sink, PSRAM migration, and UART runtime protect shared spool access by
saving and disabling interrupts, then restoring the previous interrupt state.
The runtime copies each outgoing chunk while locked and transmits that copy
after unlocking. Console writers can therefore continue during transmission.
PSRAM allocation happens before taking the lock.

## Positions and overflow

`write_position` is the absolute position of the next byte to append.
`send_position` is the absolute position of the oldest retained, unsent byte.
Their difference is the retained byte count, bounded by buffer capacity. A byte
at position `p` occupies `storage[p % capacity]`; the positions themselves do not
wrap at the end of the buffer. Migration copies each retained position into its
slot under the new capacity without renumbering the stream.

When the buffer is full, appending a byte overwrites the oldest retained byte.
The writer advances `send_position` to exclude that discarded byte and increments
`lost_bytes`. Thus advancing `send_position` can mean either local transport
acceptance or overflow; it is not a count of successfully delivered bytes.

The first overwrite starts a loss episode and sets `loss_marker_pending`.
`peek_spool()` then returns a synthesized loss marker before retained data. The
marker is separate from the ring, so it does not occupy storage or advance byte
positions. Once accepted by the transport, its commit clears
`loss_marker_pending` but keeps `loss_episode` set. Further overwrites do not schedule another marker until a
commit drains all retained bytes and no marker remains pending. This avoids a
stream of repeated markers while the sender is struggling to catch up.

## Peek, transmit, and commit

The runtime forms a console frame only when the Link is active, Console has
transmit credit, and no console frame is awaiting transport acceptance. Under the
spool lock, it peeks a payload and saves its exclusive end position. Peeking
copies bytes but does not consume them.

After the complete encoded frame is copied into the transport queue, the runtime
acknowledges the Link TX unit and commits the console item. This acknowledgment
transfers ownership locally; it confirms neither physical transmission nor
remote receipt. A full queue leaves the frame pending and the spool uncommitted.
A later hardware TX failure is a system fail-stop condition, not a per-frame
failure returned to the runtime. Link reset discards an unaccepted pending frame
and leaves retained spool bytes available to the new session.

Data commits use the saved absolute end position because overflow may move the
spool cursor while queue acceptance is pending. For example, if a frame copied
positions 10 through 19 and overflow has since advanced `send_position` to 15,
acceptance must advance it to 20, not add ten and skip to 25. If overflow has
already advanced past 20, acceptance leaves the cursor where it is. Marker
commits instead clear the pending-marker flag without consuming retained bytes.

## Wakeups and bounded work

After transport startup, the runtime creates a console task and registers an
output callback. Registration wakes the task for early-boot output. Subsequent
SDK writes signal it with the FreeRTOS task or ISR notification API, after
releasing the spool lock. The callback only signals; writers never wait for the
runtime mutex or transport capacity. No RTOS calls are made from the capture
path before registration.

The console task serializes one bounded core event pass with the runtime mutex.
Incoming credit and transport queue-capacity callbacks also drive core progress.
Each core event processes at most four passes, considering Control work before
Console. Queue BUSY returns immediately; a later capacity notification retries
it. The capacity notification occurs when the TX task dequeues a packet, before
physical transmission, and is not a completion acknowledgment.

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
                                    local TX completion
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
`lost_bytes`. Thus advancing `send_position` can mean either successful local
transmission or overflow; it is not a count of successfully delivered bytes.

The first overwrite starts a loss episode and sets `loss_marker_pending`.
`peek_spool()` then returns a synthesized loss marker before retained data. The
marker is separate from the ring, so it does not occupy storage or advance byte
positions. Once transmitted, its commit clears `loss_marker_pending` but keeps
`loss_episode` set. Further overwrites do not schedule another marker until a
commit drains all retained bytes and no marker remains pending. This avoids a
stream of repeated markers while the sender is struggling to catch up.

## Peek, transmit, and commit

The runtime forms a console frame only when the Link is active, Console has
transmit credit, and no console frame is awaiting local completion. Under the
spool lock, it peeks a payload and saves its exclusive end position. Peeking
copies bytes but does not consume them.

After the complete encoded frame finishes local UART transmission, the runtime
acknowledges the Link TX unit and commits the console item. This acknowledgment
is local completion, not confirmation that the remote application received it.
A failed write or an asynchronous TX fault observed after the write faults the
Link without committing the item. Retained bytes remain available to a later
session, subject to normal overwrite.

Data commits use the saved absolute end position because overflow may move the
spool cursor while transmission is in progress. For example, if a frame copied
positions 10 through 19 and overflow has since advanced `send_position` to 15,
completion must advance it to 20, not add ten and skip to 25. If overflow has
already advanced past 20, completion leaves the cursor where it is. Marker
commits instead clear the pending-marker flag without consuming retained bytes.

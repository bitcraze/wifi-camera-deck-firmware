# Camera Deck console implementation

The Camera Deck stores stdout output until it can send it to the Crazyflie over
the control link UART (connector UART2 by default). This includes startup
messages produced before the connection is ready.
Storage is limited: when it fills, new output replaces the oldest buffered bytes.
Restarting the deck clears the buffer. Reconnecting the Crazyflie does not.

`consoleservice` manages this circular buffer, called the **spool** in the code.
`uartruntime` sends its contents through the `bitcraze.console` service.

## Normal operation

```text
stdout -> spool -> copy a chunk -> UART send queue -> release spool bytes
                       peek                               commit
```

1. The console lines (`CONSOLE_INFO()`, `CONSOLE_WARN()`, `CONSOLE_ERROR()`)
   append one formatted line each and wake the console task. The SDK calls
   `qcc74x_console_write()` with stdout (`printf`) bytes, which do the same in
   debug builds and are dropped in release builds.
2. The task waits for an active Link connection and **credit**: permission from
   the receiver to send a frame. Only one console frame can wait for queue space.
3. `consoleservice_peek_spool()` copies a chunk without removing it. The runtime
   saves the position immediately after the chunk.
4. After the complete frame enters the send queue, the runtime calls
   `consoleservice_commit_spool_to_position()` with that position. This **commit**
   releases the spool bytes so they will not be sent again.

Queue acceptance does not confirm transmission or receipt. The transport sends
queued frames separately. A UART send failure halts the system; it does not
return bytes to the spool.

A full queue leaves the frame waiting for space. A Link reset discards that
frame, but its bytes remain in the spool for the next connection unless new
output overwrites them.

## Buffer positions and overflow

`consoleservice_spool_t` tracks two byte positions:

| Field | Meaning |
| --- | --- |
| `write_position` | Position where the next byte will be written. |
| `send_position` | Position of the first byte still waiting for queue acceptance. |

The difference is the number of buffered bytes. Positions count from spool
initialization; they do not restart at the end of the storage array. Byte `p`
uses array slot `storage[p % capacity]`.

When the spool is full, each new byte overwrites the oldest buffered byte.
The writer advances `send_position` and increments `lost_bytes`. Thus,
`send_position` advances when bytes are either accepted or lost; it does not
measure delivery to the receiver.

Writers can overwrite spool bytes while a copied frame waits for queue space.
A commit therefore uses the saved end position. For example, a frame containing
positions 10 through 19 has end position 20. If overflow moves `send_position`
to 15, the commit sets it to 20. Adding the frame length would incorrectly skip
to 25. If overflow has moved it past 20, the commit leaves it unchanged.

### Reporting lost output

The first overwrite sets both `loss_episode` and `loss_marker_pending`.
A **loss episode** lasts from that overwrite until a commit leaves the spool
empty with no marker pending.

While `loss_marker_pending` is true, `consoleservice_peek_spool()` returns
`\r\n[console data lost]\r\n` before copying more buffered output. This marker
is generated separately; it occupies no spool storage. A frame copied before
an overflow can still be accepted before the marker.

When the marker enters the transport queue, `consoleservice_commit_spool()`
clears `loss_marker_pending`. It releases no data bytes. `loss_episode` stays
true until the sender catches up, so further overwrites do not produce repeated
markers during the same episode.

## Startup and shared access

`main()` calls `consoleservice_init()` before `board_init()`. This provides a
static 4 KiB spool for early output. Once memory allocation is available,
`consoleservice_promote_spool_to_psram()` allocates a 256 KiB buffer and copies
the buffered bytes into it. Byte positions and loss flags are preserved.
If allocation fails, the 4 KiB buffer remains in use.

Spool functions do not lock internally. Callers protect shared access with
`consoleservice_lock_spool()` and `consoleservice_unlock_spool()`. These save and
disable interrupts, then restore the previous state. The runtime copies bytes
and their end position under this lock. Frame submission and memory allocation
take place outside the lock.

## Task wakeups and scheduling

In `uartruntime_init()`, after the UART transport init, the runtime creates the console task and registers
an output callback. Registration wakes the task for early output. Later stdout
writes call the callback after unlocking the spool. The callback sends a
FreeRTOS task or interrupt notification; it never waits for queue space or the
runtime mutex. Before registration, stdout capture makes no FreeRTOS calls.

The runtime mutex allows only one task at a time to update Link state. Console
notifications, new credit, and available queue space all trigger processing.
Each call makes at most four passes, checking API Service work before Console work.
The runtime does not wait for queue space. When the transmit task removes a
packet from the queue, it signals that space is available for another attempt.
That signal reports free queue space, not completed transmission.

The [Console Service specification](protocol/common/console-service.md) defines
the shared protocol rules for senders and receivers.

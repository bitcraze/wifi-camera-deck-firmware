# Console Service 1.0

The Console Service sends console output from a device (the Common Link
**Target**) to its connected host (the **Initiator**). It buffers output while
the connection is unavailable or the receiver cannot accept more data. Buffer
space is limited, so the service cannot guarantee complete output since startup.

The service identifier is `bitcraze.console`, version 1.0. The Initiator must
discover its numeric handle from the service catalog for each Link session.
It must not assume a fixed handle.

## Data format

Version 1.0 sends data only from Target to Initiator. Each Common Link
normal-service frame contains the next chunk of console bytes, with no extra
Console header. Its payload can contain zero bytes up to the maximum payload
size negotiated by the Link.

Output uses UTF-8, but a frame can split a character and the stream can contain
invalid UTF-8. Display software must keep incomplete characters between frames
and tolerate invalid sequences. A frame boundary does not mark a line ending.

CRTP packet sizes, source identifiers, and commands to enable a viewer belong
to adapters outside this service. They do not change the Console payload.

## Buffering and sending

The Target keeps output in a buffer until its local transport accepts it.
This is what **retained output** means in this specification. Acceptance occurs
when the transport takes a complete encoded frame into its send queue. It does
not confirm physical transmission or receipt by the Initiator.

If the queue is full, the Target keeps the data for retry. After acceptance,
the Target releases those bytes from its console buffer. Reconnecting resumes
with the oldest bytes still buffered; it does not replay accepted bytes.
Restarting the Target clears the buffer. Restarting or disconnecting only the
Initiator does not.

Common Link **Frame-Slot Credit** is the receiver's permission to send frames.
The Target must have Console credit before it forms a frame. If a downstream
consumer cannot accept output, the Initiator must withhold Console receive
credit instead of silently discarding accepted frames.

## Buffer overflow

When the buffer is full, new output replaces the oldest buffered bytes. This
is the service's only intentional discard point.

The sender inserts one `[console data lost]` marker before the remaining
buffered output. Further overwrites do not produce another marker until the
local transport has accepted the marker and all remaining buffered bytes. This interval is
called a **loss episode**. A frame prepared before the overflow can precede
the marker.

Buffer sizes, startup capture, and hardware failure handling depend on the
device. See the [Camera Deck implementation](../../console-implementation.md)
for those details.

# Use a layered UART control link

The Camera Deck control link uses a thin Camera Deck UART Frame with service demultiplexing only, a mandatory Link Management Service as service 0, and a separate path/value Control Service for the Control Data Model. This separates point-to-point UART lifecycle, safety, and backpressure from application control semantics, avoids forcing opcode or request identifiers onto future routed services, and keeps room for CPX, CRTP, or other payloads to be carried as independent services.

The v1 frame contains only magic bytes, frame version, service, length, payload, and CRC. Software backpressure is handled by Link Management using per-service, per-direction Frame-Slot Credit because the Camera Deck hardware does not provide RTS/CTS and the lower layer must not silently drop accepted frames.

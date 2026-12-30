# Video stream

The deck sends the video of its camera as JPEG frames over UDP, to one client
at a time. The deck announces the stream over mDNS as a `_bccam._udp` service
on its port, see [Network](network.md#hostname).

## Registration

A client registers by sending a UDP packet to port 5005 of the deck. The
content of the packet does not matter. The deck then sends the frames to the
address and port the packet came from.

- The stream goes to the client that sent the last packet: a packet from
  another client moves the stream to that client. A client can send packets
  again at any time, to keep its registration.
- The deck does not know when a client goes away, since nothing comes back
  over UDP. It sends to the client until another one registers or the deck
  restarts.
- When the network goes down, the stream pauses. It resumes to the same
  client when the network is back.

## Packets

Each frame is split into datagrams of 1412 bytes, in this format, with the
numbers little-endian:

```c
typedef struct __attribute__((packed)) {
    uint32_t frame_nmbr;   // frame number
    uint32_t packet_idx;   // index of this datagram in the frame, from 0
    uint32_t packet_nmbr;  // number of datagrams in the frame
    uint8_t  payload[1400];
} camera_deck_packet_t;
```

The payloads of a frame, in order of `packet_idx`, give the JPEG image. The
last payload is padded with zeros after the end of the image.

The datagrams have no UDP checksum.

The frame number counts the frames the camera made since it started. Frames
the deck skipped to catch up with the camera, or could not send, leave gaps
in the frame numbers. A frame whose datagrams cannot all be sent is cut
short, so a client drops a frame that misses datagrams.

The format is defined in `src/mjpegstreamer/mjpegstreamer.c`.

# Source

Camera deck firmware application source lives here.

The initial source was extracted from the UDP PoC in `../QCCSDK-QCC74x/examples/peripherals/mjpeg/mjpeg_cam_stream`, which remains the read-only reference while we clean up the project. The current module split is:

- `camera`: DVP camera and MJPEG encoder setup
- `transport_udp`: camera deck UDP frame transport
- `wifi`: station setup and network events
- `status_led`: board status LEDs
- `camera_deck_packet`: documented packet format shared with clients

# Source

Owl firmware application source will live here.

The UDP PoC in `../QCCSDK-QCC74x/examples/peripherals/mjpeg/mjpeg_cam_stream` is the read-only reference for the first extraction pass. The intended module split is:

- `camera`: DVP camera and MJPEG encoder setup
- `transport_udp`: Owl UDP frame transport
- `wifi`: station setup and network events
- `status_led`: board status LEDs
- `owl_packet`: documented packet format shared with clients

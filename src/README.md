# Source

Camera deck firmware application source lives here.

The current module split is:

- `camera`: DVP camera and MJPEG encoder setup
- `transport_udp`: camera deck UDP frame transport
- `wifi`: station setup and network events
- `status_led`: board status LEDs
- `camera_deck_packet`: documented packet format shared with clients

#pragma once

/*
 * Makes the deck findable with mDNS (RFC 6762) and DNS-SD (RFC 6763) as host
 * bccam-XXXXXX.local and as a _bccam._udp service on the MJPEG stream port,
 * where XXXXXX is the end of the WiFi MAC address.
 */

#include <stdint.h>

/* Creates the responder task. 0 on success. */
int32_t mdnsresponder_init(void);

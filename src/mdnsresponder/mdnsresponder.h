#pragma once

/*
 * Makes the deck findable with mDNS (RFC 6762) and DNS-SD (RFC 6763) as host
 * <hostname>.local and as a _bccam._udp service on the MJPEG stream port,
 * where hostname is network.hostname, bccam-XXXXXX by default, XXXXXX being
 * the end of the WiFi MAC address. Answers on the station's network or on
 * the deck's own AP, whichever is up.
 */

#include <stdint.h>

/* Creates the responder task. 0 on success. */
int32_t mdnsresponder_init(void);

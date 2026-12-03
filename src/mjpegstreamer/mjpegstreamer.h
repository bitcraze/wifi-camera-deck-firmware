#pragma once

#include <stdint.h>

#define MJPEGSTREAMER_UDP_PORT 5005

typedef enum {
    MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK,
    MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT,
    MJPEGSTREAMER_STATE_STREAMING,
    /* Creating or binding the UDP socket, or receiving the client
     * registration, failed. The streamer has stopped. */
    MJPEGSTREAMER_STATE_FAILED,
} mjpegstreamer_state_t;

/* Creates the streamer task. 0 on success. */
int32_t mjpegstreamer_init(void);
mjpegstreamer_state_t mjpegstreamer_get_state(void);

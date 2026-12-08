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

/* Frames since boot, never reset. */
typedef struct {
    uint32_t sent;
    uint32_t dropped_no_memory;
    uint32_t dropped_link_stalled;
    uint32_t dropped_send_error;
    uint32_t dropped_invalid;
} mjpegstreamer_counts_t;

/* Creates the streamer task. 0 on success. */
int32_t mjpegstreamer_init(void);
mjpegstreamer_state_t mjpegstreamer_get_state(void);
int32_t mjpegstreamer_get_counts(mjpegstreamer_counts_t *counts);

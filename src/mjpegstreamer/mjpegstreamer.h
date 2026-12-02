#pragma once

#include <stdint.h>

#define MJPEGSTREAMER_UDP_PORT 5005

#define ADJUST_QUALITY 0
#define PREFER_QUALITY_OVER_FPS 0

#define INCREAESE_QUALITY_AFTER_SUCCESSFUL_SENDS (30)
#define DECREASE_QUALITY_AT_MEM_USED_PERCENTAGE  (0.75f)
#define MULTIPLICATIVE_DECREASE_ON_FAILURE       (0.5f)
#define MULTIPLICATIVE_INCREASE_ON_SUCCESS       (1.1f)
#define MAX_FPS_DIVIDER                          (5)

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

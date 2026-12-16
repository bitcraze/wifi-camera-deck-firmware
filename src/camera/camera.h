#pragma once

#include <stdint.h>
#include <stdbool.h>

#define MAX_JPEG_FRAME_SIZE (1024 * 1024)

typedef enum {
    /* Scanning for the sensor and starting the pipeline. */
    CAMERA_STATE_STARTING,
    /* Capturing continuously. */
    CAMERA_STATE_CAPTURING,
    /* The camera stopped, for example no camera sensor was found. Lasts
     * until restart. */
    CAMERA_STATE_ERROR,
} camera_state_t;

/* Creates the frame signal, the locks and the camera task. 0 on success. */
int32_t  camera_init(void);
uint32_t camera_get_total_frames(void);
/* Waits up to timeout_ms for a finished frame and copies it into buf. Older waiting frames are
 * dropped. -EAGAIN if no frame came, -EMSGSIZE if the frame is empty or larger than buf_size (it is
 * dropped too). */
int32_t  camera_take_frame(uint8_t *buf, uint32_t buf_size, uint32_t *len, uint32_t *frame_number,
                           uint32_t timeout_ms);
void     camera_discard_pending_frames(void);
void     camera_set_client_connected(bool connected);
camera_state_t camera_get_state(void);
int32_t  camera_set_color(bool enable);
int32_t  camera_get_color(bool *enable);
/* Restarts the JPEG encoder. */
int32_t  camera_set_jpeg_quality(uint8_t quality);
int32_t  camera_get_jpeg_quality(uint8_t *quality);
/* Frames the encoder finished since boot. */
int32_t  camera_get_frames_encoded(uint32_t *count);
/* -EAGAIN, with the error detail, while the video restarts after a framing change. */
int32_t  camera_check_not_restarting(void);

typedef struct {
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
} camera_rect_t;

/* A factor per axis. */
typedef struct {
    uint8_t x;
    uint8_t y;
} camera_factor_t;

typedef struct {
    /* The part of the 1280x720 view that is read out; (0, 0) is the top-left corner. */
    camera_rect_t   crop;
    /* Read every nth column (x) and row (y), 1 to 4. */
    camera_factor_t skip;
    /* Average n columns (x) or rows (y) into one pixel. */
    camera_factor_t binning;
    /* Scale the picture down by a whole factor per axis, 1 to 4. */
    camera_factor_t scale;
} camera_framing_t;

/* Crop, skipping, binning and scaling are set together. -EINVAL if the sensor can't do the
 * combination or the result doesn't fit. Restarts the video. */
int32_t  camera_set_framing(const camera_framing_t *framing);
int32_t  camera_get_framing(camera_framing_t *framing);

/* Left-right and top-bottom, relative to the upright picture. The crop is in the picture after
 * this, so it stays the same part of the picture and not of the scene. Restarts the video. */
int32_t  camera_set_mirror(bool enable);
int32_t  camera_get_mirror(bool *enable);
int32_t  camera_set_flip(bool enable);
int32_t  camera_get_flip(bool *enable);

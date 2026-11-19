#pragma once

#include <stdint.h>
#include <stdbool.h>

#define FRAME_QUEUE_SIZE    3
#define MAX_JPEG_FRAME_SIZE (250 * 1024)

/* Small struct passed through queue - pointer into MJPEG hardware buffer */
typedef struct {
    uint8_t *data;
    uint32_t len;
    uint32_t frame_number;
    uint32_t restart;  /* pipeline restart the frame belongs to */
} frame_info_t;

void     camera_init(void);
void     camera_start(void);
uint32_t camera_get_total_frames(void);
bool     camera_receive_frame(frame_info_t *frame_info, uint32_t timeout_ms);
void     camera_discard_pending_frames(void);
bool     camera_release_frame(const frame_info_t *frame_info);
void     camera_set_client_connected(bool connected);
uint8_t  camera_get_mjpeg_quality(void);
void     camera_set_mjpeg_quality(uint8_t quality);
int32_t  camera_set_color(bool enable);
int32_t  camera_get_color(bool *enable);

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

/* The part of the 1280x720 view that is read out; (0, 0) is the top-left corner.
 * -EINVAL if it doesn't fit the current skipping. Restarts the video. */
int32_t  camera_set_crop(const camera_rect_t *crop);
int32_t  camera_get_crop(camera_rect_t *crop);

/* Read every nth column (x) and row (y), 1 to 4. -EINVAL if the current crop
 * doesn't fit. Restarts the video. */
int32_t  camera_set_skip(const camera_factor_t *skip);
int32_t  camera_get_skip(camera_factor_t *skip);

/* Average n columns (x) or rows (y) into one pixel. -EINVAL if the sensor can't
 * bin that way or the result doesn't fit the current crop and skip. Restarts the
 * video. */
int32_t  camera_set_binning(const camera_factor_t *binning);
int32_t  camera_get_binning(camera_factor_t *binning);

/* Scale the picture down by a whole factor per axis, 1 to 4. -EINVAL if the
 * result doesn't fit. Restarts the video. */
int32_t  camera_set_scale(const camera_factor_t *scale);
int32_t  camera_get_scale(camera_factor_t *scale);

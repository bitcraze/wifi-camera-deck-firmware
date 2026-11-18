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


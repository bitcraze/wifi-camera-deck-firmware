#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "FreeRTOS.h"
#include "queue.h"

#define FRAME_QUEUE_SIZE    3
#define MAX_JPEG_FRAME_SIZE (250 * 1024)

/* Small struct passed through queue - pointer into MJPEG hardware buffer */
typedef struct {
    uint8_t *data;
    uint32_t len;
    uint32_t frame_number;
} Frame_info_t;

void          camera_init(void);
void          camera_start_task(void);
QueueHandle_t camera_get_queue(void);
uint32_t      camera_get_total_frames(void);
void          camera_pop_frame(void);
void          camera_set_client_connected(bool connected);
void          camera_set_mjpeg_quality(uint8_t quality);

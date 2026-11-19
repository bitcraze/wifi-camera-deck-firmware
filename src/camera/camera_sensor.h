#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "camera.h"

struct image_sensor_config_s;

void                          camera_sensor_init(void);
struct image_sensor_config_s *camera_sensor_scan(void);
int32_t                       camera_sensor_set_auto_exposure(bool enable);
int32_t                       camera_sensor_get_auto_exposure(bool *enable);
/* The exposure in use. Setting it returns -EBUSY while auto exposure is on, and -EINVAL when a
 * frame would take longer than 800 ms at the current line length. */
int32_t                       camera_sensor_set_exposure(uint16_t rows);
int32_t                       camera_sensor_get_exposure(uint16_t *rows);
int32_t                       camera_sensor_set_auto_white_balance(bool enable);
int32_t                       camera_sensor_get_auto_white_balance(bool *enable);
/* Raw 10-bit gains, relative to green (reset value 0x100). Setting one returns -EBUSY
 * while auto white balance is on, and -EINVAL above 0x3FF. */
int32_t                       camera_sensor_set_red_gain(uint16_t gain);
int32_t                       camera_sensor_get_red_gain(uint16_t *gain);
int32_t                       camera_sensor_set_blue_gain(uint16_t gain);
int32_t                       camera_sensor_get_blue_gain(uint16_t *gain);

typedef struct {
    camera_rect_t   crop;
    camera_factor_t skip;
    camera_factor_t binning;
    camera_factor_t scale;
} camera_readout_t;

/* Crop, skipping, binning and scaling are set together. -EINVAL if the sensor can't do it, or if
 * the manual exposure would make a frame longer than 800 ms at the new line length.
 * The sensor then sends line_count lines of line_width pixels with line_total clocks per line
 * (HTS). The picture starts at pixel line_offset of each line and is the first lines of the
 * frame. */
int32_t                       camera_sensor_check_readout(const camera_readout_t *readout);
int32_t                       camera_sensor_set_readout(const camera_readout_t *readout, uint16_t *line_width,
                                                        uint16_t *line_offset, uint16_t *line_count,
                                                        uint16_t *line_total);
int32_t                       camera_sensor_get_readout(camera_readout_t *readout);
/* Lines per frame (VTS), or the exposure when that is longer, since it stretches the frame. */
int32_t                       camera_sensor_get_frame_lines(uint16_t *lines);

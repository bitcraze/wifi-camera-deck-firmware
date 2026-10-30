#pragma once

#include <stdbool.h>
#include <stdint.h>

struct image_sensor_config_s;

void                          camera_sensor_init(void);
struct image_sensor_config_s *camera_sensor_scan(void);
int32_t                       camera_sensor_set_auto_exposure(bool enable);
int32_t                       camera_sensor_get_auto_exposure(bool *enable);
/* The exposure in use. Setting it returns -EBUSY while auto exposure is on. */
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

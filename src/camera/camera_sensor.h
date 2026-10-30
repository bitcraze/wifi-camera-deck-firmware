#pragma once

#include <stdbool.h>
#include <stdint.h>

struct image_sensor_config_s;

void                          camera_sensor_init(void);
struct image_sensor_config_s *camera_sensor_scan(void);
int32_t                       camera_sensor_set_color(bool enable);
int32_t                       camera_sensor_get_color(bool *enable);
int32_t                       camera_sensor_set_auto_exposure(bool enable);
int32_t                       camera_sensor_get_auto_exposure(bool *enable);
/* The exposure in use. Setting it returns -EBUSY while auto exposure is on. */
int32_t                       camera_sensor_set_exposure(uint16_t rows);
int32_t                       camera_sensor_get_exposure(uint16_t *rows);

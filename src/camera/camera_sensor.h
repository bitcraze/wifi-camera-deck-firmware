#pragma once

#include <stdbool.h>
#include <stdint.h>

struct image_sensor_config_s;

void                          camera_sensor_init(void);
struct image_sensor_config_s *camera_sensor_scan(void);
int32_t                       camera_sensor_set_color(bool enable);
int32_t                       camera_sensor_get_color(bool *enable);

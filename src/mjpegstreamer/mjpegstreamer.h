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

void mjpegstreamer_init(void);
void mjpegstreamer_start(void);

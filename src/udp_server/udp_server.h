#pragma once

#include <stdint.h>

#define ADJUST_QUALITY 1
#define PREFER_QUALITY_OVER_FPS 0

#define INCREAESE_QUALITY_AFTER_SUCCESSFUL_SENDS (30)  // in ms
#define DECREASE_QUALITY_AT_MEM_USED_PERCENTAGE (0.75f)
#define MULTIPLICATIVE_DECREASE_ON_FAILURE (0.5f)
#define MULTIPLICATIVE_INCREASE_ON_SUCCESS (1.1f)
#define MAX_FPS_DIVIDER (5)

void udp_server_init(void);
void udp_server_start_task(void);

/* Called by the WiFi firmware on network events */
void wifi_event_handler(uint32_t code);

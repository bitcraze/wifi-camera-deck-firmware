#pragma once

#include <stdbool.h>
#include <stdint.h>

void wifi_init(void);
void wifi_start(void);
bool wifi_get_connected(void);
bool wifi_get_network_ready(void);

/* SDK callout, called by the WiFi firmware on network events.*/
void wifi_event_handler(uint32_t code);

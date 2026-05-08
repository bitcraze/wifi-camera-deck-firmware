#pragma once

#include <stdbool.h>
#include <stdint.h>

void wifi_init(void);
bool wifi_is_connected(void);
bool wifi_has_ip(void);

/* Called by the WiFi firmware on network events */
void wifi_event_handler(uint32_t code);

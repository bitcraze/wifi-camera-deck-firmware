#pragma once

#include <stdbool.h>
#include <stdint.h>

struct netif;

void wifi_init(void);
void wifi_start(void);
bool wifi_get_connected(void);
bool wifi_get_network_ready(void);
int32_t wifi_set_auto_reconnect(bool enable);
int32_t wifi_get_auto_reconnect(bool *enable);
/* The station interface, NULL until the WiFi firmware has created it */
struct netif *wifi_get_netif(void);

/* SDK callout, called by the WiFi firmware on network events.*/
void wifi_event_handler(uint32_t code);

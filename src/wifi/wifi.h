#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIFI_NETWORK_NAME_MAX_LEN 32

struct netif;

void wifi_init(void);
void wifi_start(void);
bool wifi_get_connected(void);
bool wifi_get_network_ready(void);
int32_t wifi_set_auto_reconnect(bool enable);
int32_t wifi_get_auto_reconnect(bool *enable);
/* Stores the network and starts joining it. */
int32_t wifi_set_network(const char *name, const char *password);
/* The network the deck is set to join, which it isn't necessarily on. */
int32_t wifi_get_network_name(char *name, size_t size);
/* The station interface, NULL until the WiFi firmware has created it */
struct netif *wifi_get_netif(void);

/* SDK callout, called by the WiFi firmware on network events.*/
void wifi_event_handler(uint32_t code);

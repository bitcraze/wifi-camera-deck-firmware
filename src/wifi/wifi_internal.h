#pragma once

/* Provided by wifi.c to the other units of the wifi module. */

#include <stdint.h>

struct netif;

/**
 * @brief The netif of the station interface, or of the AP interface, a
 * wifi_mode_t. NULL until the WiFi firmware has created it.
 */
struct netif *wifi_get_netif(uint8_t mode);

/**
 * @brief The number of channels the country of the board allows: channels 1
 * to this.
 */
uint8_t wifi_get_country_channel_count(void);

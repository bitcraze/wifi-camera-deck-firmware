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
 * @brief The time since the last frame from the AP joined, in milliseconds:
 * a beacon, data, or the acknowledgment of a frame of the deck.
 *
 * @return 0, or -ENOTCONN if the SDK has no AP.
 */
int32_t wifi_get_ap_silence(uint32_t *silent_ms);

/**
 * @brief Send a null data frame to the AP joined, so that it is heard if it is
 * there: it acknowledges the frame. An AP that restarted, and forgot the deck,
 * answers with a deauthentication, after which the SDK leaves.
 */
void wifi_send_probe(void);

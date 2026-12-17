#pragma once

/* The width and the centre frequency of a WiFi channel in the 2.4 GHz band,
 * free of SDK dependencies. Internal header of the wifi module. */

#include <stddef.h>
#include <stdint.h>

/* The part of the band that a network uses. */
typedef struct {
    uint16_t center_freq;  // centre of the whole channel, in MHz, 0 if not known
    uint8_t width;         // in MHz, 20 or 40, 0 if not known
} wifi_channel_t;

/**
 * @brief The centre frequency of a 20 MHz channel, in MHz.
 *
 * @return 0 for a channel outside 1 to 14.
 */
uint16_t wifi_channel_freq(uint8_t channel);

/**
 * @brief A 20 MHz channel. Not known if channel is outside 1 to 14.
 */
wifi_channel_t wifi_channel_20mhz(uint8_t channel);

/**
 * @brief The channel that an AP announces in a beacon or a probe response:
 * 40 MHz if its HT Operation element says so, else 20 MHz.
 *
 * @param channel The primary channel of the AP, 1 to 14.
 * @param ies     The information elements of the frame.
 * @param len     Their length in bytes. A cut element ends the list.
 */
wifi_channel_t wifi_channel_of_ies(uint8_t channel, const uint8_t *ies, size_t len);

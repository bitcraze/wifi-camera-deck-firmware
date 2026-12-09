#pragma once

/* The country codes of the path wifi.country, and the channels each allows:
 * the list of the bitcraze.wifi contract, which is the list of the WiFi
 * manager of the SDK (country_list in libqcc74x_fhost.a). Internal header of
 * the wifi module. */

#include <stddef.h>
#include <stdint.h>

#define WIFI_COUNTRY_CODE_LEN 2u
/* The country after boot: "world", the channels allowed everywhere. */
#define WIFI_COUNTRY_DEFAULT "WW"

/**
 * @brief The number of channels a country code allows: channels 1 to this.
 *
 * @param code A code of the list: two uppercase letters, not NUL-terminated.
 * @param len  The length of code.
 *
 * @return 11, 13 or 14, or 0 if the code is not in the list.
 */
uint8_t wifi_country_channel_count(const char *code, size_t len);

/**
 * @brief The number of codes in the list, for the tests.
 */
size_t wifi_country_count(void);

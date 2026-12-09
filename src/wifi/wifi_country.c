#include "wifi_country.h"

#include <string.h>

typedef struct {
    char code[WIFI_COUNTRY_CODE_LEN + 1];
    uint8_t channel_count;
} wifi_country_t;

/* The list of the bitcraze.wifi contract, in the order of the contract. The
 * SDK holds the same codes and channel counts (country_list in
 * libqcc74x_fhost.a, read with wifi_mgmr_get_channel_nums()); the SDK accepts
 * any code and gives 11 channels to the ones it does not know, so the deck
 * checks the codes against this list. */
static const wifi_country_t s_countries[] = {
    { "AT", 13 }, { "AU", 13 }, { "BE", 13 }, { "BG", 13 }, { "BR", 13 }, { "CA", 11 },
    { "CH", 13 }, { "CN", 13 }, { "CY", 13 }, { "CZ", 13 }, { "DE", 13 }, { "DK", 13 },
    { "EE", 13 }, { "ES", 13 }, { "EU", 13 }, { "FI", 13 }, { "FR", 13 }, { "GB", 13 },
    { "GR", 13 }, { "HR", 13 }, { "HU", 13 }, { "IE", 13 }, { "IN", 13 }, { "IT", 13 },
    { "JP", 14 }, { "KR", 13 }, { "LT", 13 }, { "LU", 13 }, { "LV", 13 }, { "MT", 13 },
    { "NL", 13 }, { "NZ", 13 }, { "PL", 13 }, { "PT", 13 }, { "RO", 13 }, { "SE", 13 },
    { "SI", 13 }, { "SK", 13 }, { "TH", 13 }, { "TW", 11 }, { "US", 11 }, { "WW", 11 },
};

#define WIFI_COUNTRY_COUNT (sizeof(s_countries) / sizeof(s_countries[0]))

uint8_t wifi_country_channel_count(const char *code, size_t len)
{
    if (code == NULL || len != WIFI_COUNTRY_CODE_LEN) {
        return 0;
    }
    for (size_t i = 0; i < WIFI_COUNTRY_COUNT; i++) {
        if (memcmp(s_countries[i].code, code, WIFI_COUNTRY_CODE_LEN) == 0) {
            return s_countries[i].channel_count;
        }
    }
    return 0;
}

size_t wifi_country_count(void)
{
    return WIFI_COUNTRY_COUNT;
}

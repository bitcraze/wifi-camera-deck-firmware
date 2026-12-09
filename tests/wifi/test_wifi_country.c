#include "wifi_country.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures;

#define CHECK(cond_)                                                       \
    do {                                                                   \
        if (!(cond_)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond_);        \
            s_failures++;                                                  \
        }                                                                  \
    } while (0)

static uint8_t channels(const char *code)
{
    return wifi_country_channel_count(code, strlen(code));
}

/* The list of the bitcraze.wifi contract, with the channels of each code. */
static void test_the_list_of_the_contract(void)
{
    static const char *const s_13[] = {
        "AT", "AU", "BE", "BG", "BR", "CH", "CN", "CY", "CZ", "DE", "DK", "EE", "ES",
        "EU", "FI", "FR", "GB", "GR", "HR", "HU", "IE", "IN", "IT", "KR", "LT", "LU",
        "LV", "MT", "NL", "NZ", "PL", "PT", "RO", "SE", "SI", "SK", "TH",
    };
    static const char *const s_11[] = { "CA", "TW", "US", "WW" };

    for (size_t i = 0; i < sizeof(s_13) / sizeof(s_13[0]); i++) {
        if (channels(s_13[i]) != 13) {
            printf("FAIL %s: %u channels, not 13\n", s_13[i], (unsigned)channels(s_13[i]));
            s_failures++;
        }
    }
    for (size_t i = 0; i < sizeof(s_11) / sizeof(s_11[0]); i++) {
        if (channels(s_11[i]) != 11) {
            printf("FAIL %s: %u channels, not 11\n", s_11[i], (unsigned)channels(s_11[i]));
            s_failures++;
        }
    }
    CHECK(channels("JP") == 14);
    /* No other code */
    CHECK(wifi_country_count() == sizeof(s_13) / sizeof(s_13[0]) + sizeof(s_11) / sizeof(s_11[0]) + 1);
}

static void test_the_default_is_in_the_list(void)
{
    CHECK(strlen(WIFI_COUNTRY_DEFAULT) == WIFI_COUNTRY_CODE_LEN);
    CHECK(channels(WIFI_COUNTRY_DEFAULT) == 11);
}

static void test_other_codes_are_refused(void)
{
    CHECK(channels("NO") == 0);
    CHECK(channels("se") == 0);
    CHECK(channels("Se") == 0);
    CHECK(channels("00") == 0);
    CHECK(channels("") == 0);
    CHECK(channels("S") == 0);
    CHECK(channels("SEX") == 0);
    CHECK(wifi_country_channel_count(NULL, 2) == 0);
    /* Only the two bytes given are read */
    CHECK(wifi_country_channel_count("SEX", 2) == 13);
    CHECK(wifi_country_channel_count("S\0", 2) == 0);
}

int main(void)
{
    test_the_list_of_the_contract();
    test_the_default_is_in_the_list();
    test_other_codes_are_refused();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("wifi country tests passed\n");
    return EXIT_SUCCESS;
}

#include "wifi_channel.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

static int s_failures;

#define CHECK(cond_)                                                       \
    do {                                                                   \
        if (!(cond_)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond_);        \
            s_failures++;                                                  \
        }                                                                  \
    } while (0)

/* An SSID element, then the HT Operation element with this first information
 * byte, then a vendor element. */
static wifi_channel_t channel_of(uint8_t channel, uint8_t info)
{
    const uint8_t ies[] = { 0, 3, 'n', 'e', 't', 61, 22, channel, info, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 221, 1, 0 };
    return wifi_channel_of_ies(channel, ies, sizeof(ies));
}

static bool is(wifi_channel_t channel, uint8_t width, uint16_t center)
{
    return channel.width == width && channel.center_freq == center;
}

static void test_freq(void)
{
    CHECK(wifi_channel_freq(0) == 0);
    CHECK(wifi_channel_freq(1) == 2412);
    CHECK(wifi_channel_freq(6) == 2437);
    CHECK(wifi_channel_freq(13) == 2472);
    CHECK(wifi_channel_freq(14) == 2484);
    CHECK(wifi_channel_freq(15) == 0);
    CHECK(is(wifi_channel_20mhz(11), 20, 2462));
    CHECK(is(wifi_channel_20mhz(0), 0, 0));
}

static void test_ht_operation(void)
{
    CHECK(is(channel_of(6, 0x00), 20, 2437));
    /* Any width allowed, but no secondary channel */
    CHECK(is(channel_of(6, 0x04), 20, 2437));
    CHECK(is(channel_of(1, 0x05), 40, 2422));
    CHECK(is(channel_of(11, 0x07), 40, 2452));
    /* 2 is reserved */
    CHECK(is(channel_of(6, 0x06), 20, 2437));
    /* A secondary channel, but 20 MHz only for now */
    CHECK(is(channel_of(6, 0x01), 20, 2437));
    /* The other bits do not matter */
    CHECK(is(channel_of(6, 0xfd), 40, 2447));
    CHECK(is(channel_of(0, 0x05), 0, 0));
}

static void test_without_ht_operation(void)
{
    const uint8_t ies[] = { 0, 3, 'n', 'e', 't', 3, 1, 6 };

    CHECK(is(wifi_channel_of_ies(6, ies, sizeof(ies)), 20, 2437));
    CHECK(is(wifi_channel_of_ies(6, NULL, 0), 20, 2437));
}

/* The frames come from the air: every cut is read within its length, under
 * the address sanitizer. */
static void test_cut_elements(void)
{
    const uint8_t ies[] = { 0, 1, 'a', 61, 2, 6, 0x05 };
    const uint8_t too_short[] = { 61, 1, 6 };

    CHECK(is(wifi_channel_of_ies(6, ies, sizeof(ies)), 40, 2447));
    for (size_t len = 1; len < sizeof(ies); len++) {
        uint8_t *cut = malloc(len);
        for (size_t i = 0; i < len; i++) {
            cut[i] = ies[i];
        }
        CHECK(is(wifi_channel_of_ies(6, cut, len), 20, 2437));
        free(cut);
    }
    CHECK(is(wifi_channel_of_ies(6, too_short, sizeof(too_short)), 20, 2437));
}

int main(void)
{
    test_freq();
    test_ht_operation();
    test_without_ht_operation();
    test_cut_elements();

    if (s_failures != 0) {
        printf("%d failure(s)\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("wifi channel tests passed\n");
    return EXIT_SUCCESS;
}

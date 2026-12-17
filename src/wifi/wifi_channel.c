#include "wifi_channel.h"

#define CHANNEL_14 14u
#define CHANNEL_14_FREQ 2484u
#define CHANNEL_0_FREQ 2407u
#define CHANNEL_SPACING 5u

/* IEEE 802.11 HT Operation element: the primary channel, then five bytes of
 * information. The first holds the secondary channel offset in bits 0 and 1,
 * and the STA Channel Width in bit 2: 0 for 20 MHz only. */
#define IE_HT_OPERATION 61u
#define HT_OPERATION_MIN_LEN 2u
#define HT_SECONDARY_MASK 0x03u
#define HT_SECONDARY_ABOVE 1u
#define HT_SECONDARY_BELOW 3u
#define HT_WIDTH_ANY 0x04u

/* A 40 MHz channel is centred between its two 20 MHz channels. */
#define HT40_CENTER_OFFSET 10u

uint16_t wifi_channel_freq(uint8_t channel)
{
    if (channel == 0 || channel > CHANNEL_14) {
        return 0;
    }
    return channel == CHANNEL_14 ? CHANNEL_14_FREQ : (uint16_t)(CHANNEL_0_FREQ + CHANNEL_SPACING * channel);
}

wifi_channel_t wifi_channel_20mhz(uint8_t channel)
{
    const uint16_t freq = wifi_channel_freq(channel);

    return (wifi_channel_t){ .center_freq = freq, .width = freq != 0 ? 20 : 0 };
}

wifi_channel_t wifi_channel_of_ies(uint8_t channel, const uint8_t *ies, size_t len)
{
    wifi_channel_t result = wifi_channel_20mhz(channel);

    if (result.width == 0) {
        return result;
    }
    for (size_t pos = 0; pos + 2 <= len && pos + 2 + ies[pos + 1] <= len; pos += 2u + ies[pos + 1]) {
        if (ies[pos] != IE_HT_OPERATION || ies[pos + 1] < HT_OPERATION_MIN_LEN) {
            continue;
        }
        const uint8_t info = ies[pos + 3];
        const uint8_t secondary = info & HT_SECONDARY_MASK;
        if ((info & HT_WIDTH_ANY) != 0 && secondary == HT_SECONDARY_ABOVE) {
            result.width = 40;
            result.center_freq += HT40_CENTER_OFFSET;
        } else if ((info & HT_WIDTH_ANY) != 0 && secondary == HT_SECONDARY_BELOW) {
            result.width = 40;
            result.center_freq -= HT40_CENTER_OFFSET;
        }
        break;
    }
    return result;
}

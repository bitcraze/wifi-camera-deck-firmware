#include "led_core.h"

#include <limits.h>
#include <stddef.h>

static const led_core_pattern_t pattern_off = { LED_CORE_EFFECT_OFF, 0u, 0u };
static const led_core_pattern_t pattern_on = { LED_CORE_EFFECT_ON, 0u, 0u };
/* Waiting for something to happen */
static const led_core_pattern_t pattern_slow_blink = { LED_CORE_EFFECT_BLINK, 100u, 900u };
/* Progressing, or ready */
static const led_core_pattern_t pattern_blink = { LED_CORE_EFFECT_BLINK, 500u, 500u };

static bool time_reached(uint32_t now_ms, uint32_t deadline_ms)
{
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

static bool pattern_equal(const led_core_pattern_t *left, const led_core_pattern_t *right)
{
    return left->effect == right->effect && left->on_ms == right->on_ms &&
           left->off_ms == right->off_ms;
}

static uint32_t blink_period_ms(const led_core_pattern_t *pattern)
{
    return pattern->on_ms + pattern->off_ms;
}

static bool channel_active(const led_core_channel_t *channel, uint32_t now_ms)
{
    switch (channel->pattern.effect) {
        case LED_CORE_EFFECT_ON:
            return true;
        case LED_CORE_EFFECT_BLINK: {
            uint32_t period_ms = blink_period_ms(&channel->pattern);
            if (period_ms == 0u) {
                return false;
            }
            return (now_ms - channel->phase_started_ms) % period_ms < channel->pattern.on_ms;
        }
        case LED_CORE_EFFECT_OFF:
        default:
            return false;
    }
}

static uint32_t channel_next_transition_delay_ms(const led_core_channel_t *channel,
                                                 uint32_t now_ms)
{
    uint32_t period_ms;
    uint32_t position_ms;

    if (channel->pattern.effect != LED_CORE_EFFECT_BLINK) {
        return UINT32_MAX;
    }
    period_ms = blink_period_ms(&channel->pattern);
    if (channel->pattern.on_ms == 0u || channel->pattern.off_ms == 0u) {
        return UINT32_MAX;
    }
    position_ms = (now_ms - channel->phase_started_ms) % period_ms;
    if (position_ms < channel->pattern.on_ms) {
        return channel->pattern.on_ms - position_ms;
    }
    return period_ms - position_ms;
}

static void channel_set(led_core_channel_t *channel, const led_core_pattern_t *pattern,
                        uint32_t now_ms)
{
    if (pattern_equal(&channel->pattern, pattern)) {
        return;
    }
    channel->pattern = *pattern;
    channel->phase_started_ms = now_ms;
}

static const led_core_pattern_t *red_green_pattern(wifi_conn_state_t wifi_state,
                                                   led_core_red_green_t *color)
{
    *color = LED_CORE_GREEN;
    switch (wifi_state) {
        case WIFI_CONN_STATE_DISCONNECTED:
            return &pattern_slow_blink;
        case WIFI_CONN_STATE_CONNECTING:
        case WIFI_CONN_STATE_CONNECTED:
            return &pattern_blink;
        case WIFI_CONN_STATE_GOT_IP:
            return &pattern_on;
        case WIFI_CONN_STATE_FAILED:
            *color = LED_CORE_RED;
            return &pattern_on;
        default:
            return &pattern_off;
    }
}

static const led_core_pattern_t *orange_pattern(const led_core_snapshot_t *snapshot)
{
    if (snapshot->streamer_state == MJPEGSTREAMER_STATE_FAILED) {
        return &pattern_off;
    }
    if (snapshot->streamer_state == MJPEGSTREAMER_STATE_STREAMING) {
        return &pattern_on;
    }
    if (snapshot->camera_capturing &&
        snapshot->streamer_state == MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT) {
        return &pattern_blink;
    }
    return &pattern_slow_blink;
}

static led_core_output_t startup_output(uint32_t step)
{
    static const led_core_output_t sequence[] = {
        { LED_CORE_RED, false },
        { LED_CORE_RED_GREEN_OFF, false },
        { LED_CORE_GREEN, false },
        { LED_CORE_RED_GREEN_OFF, false },
        { LED_CORE_RED_GREEN_OFF, true },
        { LED_CORE_RED_GREEN_OFF, false },
    };

    return sequence[step % 6u];
}

void led_core_init(led_core_t *core, uint32_t now_ms)
{
    if (core == NULL) {
        return;
    }

    core->red_green.pattern = pattern_off;
    core->red_green.phase_started_ms = now_ms;
    core->red_green_color = LED_CORE_GREEN;
    core->orange.pattern = pattern_off;
    core->orange.phase_started_ms = now_ms;
    core->startup_active = false;
    core->startup_step = 0u;
    core->startup_next_transition_ms = now_ms;
}

void led_core_start_startup(led_core_t *core, uint32_t now_ms)
{
    if (core == NULL) {
        return;
    }
    core->startup_active = true;
    core->startup_step = 0u;
    core->startup_next_transition_ms = now_ms + LED_CORE_STARTUP_STEP_MS;
}

void led_core_advance(led_core_t *core, uint32_t now_ms)
{
    if (core == NULL || !core->startup_active ||
        !time_reached(now_ms, core->startup_next_transition_ms)) {
        return;
    }

    core->startup_step++;
    if (core->startup_step >= LED_CORE_STARTUP_STEP_COUNT) {
        core->startup_active = false;
    } else {
        core->startup_next_transition_ms = now_ms + LED_CORE_STARTUP_STEP_MS;
    }
}

void led_core_update(led_core_t *core, const led_core_snapshot_t *snapshot, uint32_t now_ms)
{
    const led_core_pattern_t *pattern;
    led_core_red_green_t color;

    if (core == NULL || snapshot == NULL) {
        return;
    }

    pattern = red_green_pattern(snapshot->wifi_state, &color);
    if (color != core->red_green_color) {
        /* Another color is another effect: restart the phase. */
        core->red_green_color = color;
        core->red_green.pattern = pattern_off;
    }
    channel_set(&core->red_green, pattern, now_ms);
    channel_set(&core->orange, orange_pattern(snapshot), now_ms);
}

led_core_output_t led_core_get_output(const led_core_t *core, uint32_t now_ms)
{
    led_core_output_t output = { LED_CORE_RED_GREEN_OFF, false };

    if (core == NULL) {
        return output;
    }

    if (core->startup_active) {
        return startup_output(core->startup_step);
    }

    if (channel_active(&core->red_green, now_ms)) {
        output.red_green = core->red_green_color;
    }
    output.orange_on = channel_active(&core->orange, now_ms);
    return output;
}

uint32_t led_core_next_transition_delay_ms(const led_core_t *core, uint32_t now_ms)
{
    uint32_t red_green_delay_ms;
    uint32_t orange_delay_ms;

    if (core == NULL) {
        return UINT32_MAX;
    }

    if (core->startup_active) {
        if (time_reached(now_ms, core->startup_next_transition_ms)) {
            return 0u;
        }
        return core->startup_next_transition_ms - now_ms;
    }

    red_green_delay_ms = channel_next_transition_delay_ms(&core->red_green, now_ms);
    orange_delay_ms = channel_next_transition_delay_ms(&core->orange, now_ms);
    return red_green_delay_ms < orange_delay_ms ? red_green_delay_ms : orange_delay_ms;
}

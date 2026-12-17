#include "led_core.h"

#include <limits.h>
#include <stddef.h>

static const led_core_pattern_t pattern_off = { LED_CORE_EFFECT_OFF, 0u, 0u };
static const led_core_pattern_t pattern_on = { LED_CORE_EFFECT_ON, 0u, 0u };
/* Waiting for something to happen */
static const led_core_pattern_t pattern_slow_blink = { LED_CORE_EFFECT_BLINK, 100u, 900u };
/* The system is not ready */
static const led_core_pattern_t pattern_not_ready = { LED_CORE_EFFECT_BLINK, 100u, 1900u };
/* Progressing, or ready */
static const led_core_pattern_t pattern_blink = { LED_CORE_EFFECT_BLINK, 500u, 500u };
/* A module failed to initialize */
static const led_core_pattern_t pattern_init_failure = { LED_CORE_EFFECT_BLINK, 250u, 250u };

static bool pattern_active(const led_core_pattern_t *pattern, uint32_t now_ms)
{
    switch (pattern->effect) {
        case LED_CORE_EFFECT_ON:
            return true;
        case LED_CORE_EFFECT_BLINK: {
            uint32_t period_ms = pattern->on_ms + pattern->off_ms;
            if (period_ms == 0u) {
                return false;
            }
            return now_ms % period_ms < pattern->on_ms;
        }
        case LED_CORE_EFFECT_OFF:
        default:
            return false;
    }
}

static uint32_t pattern_next_transition_delay_ms(const led_core_pattern_t *pattern,
                                                 uint32_t now_ms)
{
    uint32_t period_ms;
    uint32_t position_ms;

    if (pattern->effect != LED_CORE_EFFECT_BLINK || pattern->on_ms == 0u ||
        pattern->off_ms == 0u) {
        return UINT32_MAX;
    }
    period_ms = pattern->on_ms + pattern->off_ms;
    position_ms = now_ms % period_ms;
    if (position_ms < pattern->on_ms) {
        return pattern->on_ms - position_ms;
    }
    return period_ms - position_ms;
}

static const led_core_pattern_t *red_green_pattern(const led_core_snapshot_t *snapshot,
                                                   led_core_red_green_t *color)
{
    if (snapshot->system_init_failed) {
        *color = LED_CORE_RED;
        return &pattern_init_failure;
    }
    if (snapshot->wifi_state == WIFI_CONN_STATE_FAILED || snapshot->camera_state == CAMERA_STATE_ERROR ||
        snapshot->streamer_state == MJPEGSTREAMER_STATE_FAILED) {
        *color = LED_CORE_RED;
        return &pattern_on;
    }

    *color = LED_CORE_GREEN;
    if (snapshot->streamer_state == MJPEGSTREAMER_STATE_STREAMING) {
        return &pattern_on;
    }
    if (snapshot->camera_state == CAMERA_STATE_CAPTURING && snapshot->network_ready &&
        snapshot->streamer_state == MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT) {
        return &pattern_blink;
    }
    return &pattern_not_ready;
}

static const led_core_pattern_t *orange_pattern(const led_core_snapshot_t *snapshot)
{
    if (snapshot->system_init_failed) {
        return &pattern_off;
    }
    switch (snapshot->wifi_state) {
        case WIFI_CONN_STATE_IDLE:
            return &pattern_slow_blink;
        case WIFI_CONN_STATE_CONNECTING:
        case WIFI_CONN_STATE_FAILED:
            return &pattern_blink;
        case WIFI_CONN_STATE_CONNECTED:
            /* Steady once the deck also has an address */
            if (!snapshot->network_ready) {
                return &pattern_blink;
            }
            return &pattern_on;
        default:
            return &pattern_off;
    }
}

led_core_output_t led_core_startup_sequence_output(uint32_t step)
{
    static const led_core_output_t sequence[LED_CORE_STARTUP_SEQUENCE_STEP_COUNT] = {
        { LED_CORE_GREEN, false },
        { LED_CORE_RED_GREEN_OFF, true },
        { LED_CORE_RED, false },
        { LED_CORE_RED_GREEN_OFF, false },
    };
    const led_core_output_t all_off = { LED_CORE_RED_GREEN_OFF, false };

    if (step >= LED_CORE_STARTUP_SEQUENCE_STEP_COUNT) {
        return all_off;
    }
    return sequence[step];
}

void led_core_init(led_core_t *core)
{
    if (core == NULL) {
        return;
    }

    core->red_green = pattern_off;
    core->red_green_color = LED_CORE_GREEN;
    core->orange = pattern_off;
}

void led_core_update(led_core_t *core, const led_core_snapshot_t *snapshot)
{
    if (core == NULL || snapshot == NULL) {
        return;
    }

    core->red_green = *red_green_pattern(snapshot, &core->red_green_color);
    core->orange = *orange_pattern(snapshot);
}

led_core_output_t led_core_get_output(const led_core_t *core, uint32_t now_ms)
{
    led_core_output_t output = { LED_CORE_RED_GREEN_OFF, false };

    if (core == NULL) {
        return output;
    }

    if (pattern_active(&core->red_green, now_ms)) {
        output.red_green = core->red_green_color;
    }
    output.orange_on = pattern_active(&core->orange, now_ms);
    return output;
}

uint32_t led_core_next_transition_delay_ms(const led_core_t *core, uint32_t now_ms)
{
    uint32_t red_green_delay_ms;
    uint32_t orange_delay_ms;

    if (core == NULL) {
        return UINT32_MAX;
    }

    red_green_delay_ms = pattern_next_transition_delay_ms(&core->red_green, now_ms);
    orange_delay_ms = pattern_next_transition_delay_ms(&core->orange, now_ms);
    return red_green_delay_ms < orange_delay_ms ? red_green_delay_ms : orange_delay_ms;
}

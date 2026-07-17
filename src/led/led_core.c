#include "led_core.h"

#include <limits.h>
#include <stddef.h>

static bool valid_id(led_id_t id)
{
    return id >= LED_AP && id < LED_COUNT;
}

static bool time_reached(uint32_t now_ms, uint32_t deadline_ms)
{
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

static uint32_t clamp_period(uint32_t period_ms)
{
    if (period_ms < LED_CORE_BLINK_PERIOD_MS_MIN) {
        return LED_CORE_BLINK_PERIOD_MS_MIN;
    }
    if (period_ms > LED_CORE_BLINK_PERIOD_MS_MAX) {
        return LED_CORE_BLINK_PERIOD_MS_MAX;
    }
    return period_ms;
}

static bool channel_active(const led_core_channel_t *channel, uint32_t now_ms)
{
    switch (channel->effect) {
        case LED_CORE_EFFECT_ON:
            return true;
        case LED_CORE_EFFECT_BLINK: {
            uint32_t half_period_ms = channel->period_ms / 2u;
            uint32_t elapsed_ms = now_ms - channel->phase_started_ms;
            return ((elapsed_ms / half_period_ms) % 2u) == 0u;
        }
        case LED_CORE_EFFECT_OFF:
        default:
            return false;
    }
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

    for (led_id_t id = LED_AP; id < LED_COUNT; id++) {
        core->channels[id].effect = LED_CORE_EFFECT_OFF;
        core->channels[id].period_ms = 0u;
        core->channels[id].phase_started_ms = now_ms;
    }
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

void led_core_set_on(led_core_t *core, led_id_t id, uint32_t now_ms)
{
    if (core == NULL || !valid_id(id)) {
        return;
    }
    core->channels[id].effect = LED_CORE_EFFECT_ON;
    core->channels[id].period_ms = 0u;
    core->channels[id].phase_started_ms = now_ms;
}

void led_core_set_off(led_core_t *core, led_id_t id, uint32_t now_ms)
{
    if (core == NULL || !valid_id(id)) {
        return;
    }
    core->channels[id].effect = LED_CORE_EFFECT_OFF;
    core->channels[id].period_ms = 0u;
    core->channels[id].phase_started_ms = now_ms;
}

void led_core_set_blink(led_core_t *core, led_id_t id, uint32_t period_ms, uint32_t now_ms)
{
    if (core == NULL || !valid_id(id)) {
        return;
    }
    core->channels[id].effect = LED_CORE_EFFECT_BLINK;
    core->channels[id].period_ms = clamp_period(period_ms);
    core->channels[id].phase_started_ms = now_ms;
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

    if (channel_active(&core->channels[LED_SRV], now_ms)) {
        output.red_green = LED_CORE_RED;
    } else if (channel_active(&core->channels[LED_AP], now_ms)) {
        output.red_green = LED_CORE_GREEN;
    }
    output.blue_on = channel_active(&core->channels[LED_SYS], now_ms);
    return output;
}

uint32_t led_core_next_transition_delay_ms(const led_core_t *core, uint32_t now_ms)
{
    uint32_t next_delay_ms = UINT32_MAX;

    if (core == NULL) {
        return UINT32_MAX;
    }

    if (core->startup_active) {
        if (time_reached(now_ms, core->startup_next_transition_ms)) {
            return 0u;
        }
        return core->startup_next_transition_ms - now_ms;
    }

    for (led_id_t id = LED_AP; id < LED_COUNT; id++) {
        const led_core_channel_t *channel = &core->channels[id];
        if (channel->effect == LED_CORE_EFFECT_BLINK) {
            uint32_t half_period_ms = channel->period_ms / 2u;
            uint32_t elapsed_ms = now_ms - channel->phase_started_ms;
            uint32_t delay_ms = half_period_ms - (elapsed_ms % half_period_ms);
            if (delay_ms < next_delay_ms) {
                next_delay_ms = delay_ms;
            }
        }
    }
    return next_delay_ms;
}

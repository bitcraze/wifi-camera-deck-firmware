#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

#include "led_core.h"

static void assert_output(led_core_output_t output,
                          led_core_red_green_t red_green,
                          bool blue_on)
{
    assert(output.red_green == red_green);
    assert(output.blue_on == blue_on);
}

static void test_startup_sequence_and_retained_request(void)
{
    static const led_core_output_t expected[] = {
        { LED_CORE_RED, false },
        { LED_CORE_RED_GREEN_OFF, false },
        { LED_CORE_GREEN, false },
        { LED_CORE_RED_GREEN_OFF, false },
        { LED_CORE_RED_GREEN_OFF, true },
        { LED_CORE_RED_GREEN_OFF, false },
        { LED_CORE_RED, false },
        { LED_CORE_RED_GREEN_OFF, false },
        { LED_CORE_GREEN, false },
        { LED_CORE_RED_GREEN_OFF, false },
        { LED_CORE_RED_GREEN_OFF, true },
        { LED_CORE_RED_GREEN_OFF, false },
    };
    led_core_t core;
    uint32_t now_ms = 1000u;

    led_core_init(&core, 0u);
    led_core_set_on(&core, LED_AP, 100u);
    led_core_start_startup(&core, now_ms);

    for (uint32_t step = 0u; step < 12u; step++) {
        assert_output(led_core_get_output(&core, now_ms),
                      expected[step].red_green,
                      expected[step].blue_on);
        led_core_advance(&core, now_ms + 249u);
        assert_output(led_core_get_output(&core, now_ms + 249u),
                      expected[step].red_green,
                      expected[step].blue_on);
        now_ms += 250u;
        led_core_advance(&core, now_ms);
    }

    assert_output(led_core_get_output(&core, now_ms), LED_CORE_GREEN, false);
}

static void test_request_issued_during_startup_is_retained(void)
{
    led_core_t core;

    led_core_init(&core, 0u);
    led_core_start_startup(&core, 1000u);
    led_core_set_on(&core, LED_SYS, 1100u);

    assert_output(led_core_get_output(&core, 1100u), LED_CORE_RED, false);
    for (uint32_t step = 1u; step <= LED_CORE_STARTUP_STEP_COUNT; step++) {
        led_core_advance(&core, 1000u + step * LED_CORE_STARTUP_STEP_MS);
    }
    assert_output(led_core_get_output(&core, 4000u), LED_CORE_RED_GREEN_OFF, true);
}

static void test_delayed_manager_does_not_skip_startup_states(void)
{
    led_core_t core;

    led_core_init(&core, 0u);
    led_core_start_startup(&core, 1000u);
    assert_output(led_core_get_output(&core, 1000u), LED_CORE_RED, false);

    led_core_advance(&core, 5000u);
    assert_output(led_core_get_output(&core, 5000u), LED_CORE_RED_GREEN_OFF, false);
    assert(led_core_next_transition_delay_ms(&core, 5000u) == 250u);
}

static void test_startup_deadline_wraps_without_replaying(void)
{
    led_core_t core;
    uint32_t start_ms = UINT32_MAX - 100u;

    led_core_init(&core, start_ms);
    led_core_start_startup(&core, start_ms);
    assert_output(led_core_get_output(&core, start_ms), LED_CORE_RED, false);
    assert(led_core_next_transition_delay_ms(&core, start_ms) == 250u);

    led_core_advance(&core, 148u);
    assert_output(led_core_get_output(&core, 148u), LED_CORE_RED, false);
    led_core_advance(&core, 149u);
    assert_output(led_core_get_output(&core, 149u), LED_CORE_RED_GREEN_OFF, false);
    assert(led_core_next_transition_delay_ms(&core, 149u) == 250u);
}

static void test_logical_mapping_and_red_priority(void)
{
    led_core_t core;

    led_core_init(&core, 0u);
    assert_output(led_core_get_output(&core, 3000u), LED_CORE_RED_GREEN_OFF, false);

    led_core_set_on(&core, LED_AP, 3000u);
    assert_output(led_core_get_output(&core, 3000u), LED_CORE_GREEN, false);

    led_core_set_on(&core, LED_SYS, 3000u);
    assert_output(led_core_get_output(&core, 3000u), LED_CORE_GREEN, true);

    led_core_set_on(&core, LED_SRV, 3000u);
    assert_output(led_core_get_output(&core, 3000u), LED_CORE_RED, true);

    led_core_set_off(&core, LED_SRV, 3000u);
    assert_output(led_core_get_output(&core, 3000u), LED_CORE_GREEN, true);
}

static void test_red_blink_reveals_green_or_off(void)
{
    led_core_t core;

    led_core_init(&core, 0u);
    led_core_set_on(&core, LED_AP, 3000u);
    led_core_set_blink(&core, LED_SRV, 100u, 3000u);
    assert_output(led_core_get_output(&core, 3000u), LED_CORE_RED, false);
    assert_output(led_core_get_output(&core, 3050u), LED_CORE_GREEN, false);
    assert_output(led_core_get_output(&core, 3100u), LED_CORE_RED, false);

    led_core_set_off(&core, LED_AP, 3100u);
    assert_output(led_core_get_output(&core, 3150u), LED_CORE_RED_GREEN_OFF, false);
}

static void test_upper_period_clamp(void)
{
    led_core_t core;

    led_core_init(&core, 0u);
    led_core_set_blink(&core, LED_SYS, LED_CORE_BLINK_PERIOD_MS_MAX + 1u, 1000u);

    assert(core.channels[LED_SYS].period_ms == LED_CORE_BLINK_PERIOD_MS_MAX);
    assert_output(led_core_get_output(&core, 5999u), LED_CORE_RED_GREEN_OFF, true);
    assert(led_core_next_transition_delay_ms(&core, 5999u) == 1u);
    assert_output(led_core_get_output(&core, 6000u), LED_CORE_RED_GREEN_OFF, false);
    assert(led_core_next_transition_delay_ms(&core, 6000u) == 5000u);
}

static void test_repeated_blink_request_resets_phase(void)
{
    led_core_t core;

    led_core_init(&core, 0u);
    led_core_set_blink(&core, LED_SYS, 100u, 1000u);
    assert_output(led_core_get_output(&core, 1075u), LED_CORE_RED_GREEN_OFF, false);

    led_core_set_blink(&core, LED_SYS, 100u, 1075u);
    assert_output(led_core_get_output(&core, 1075u), LED_CORE_RED_GREEN_OFF, true);
    assert(led_core_next_transition_delay_ms(&core, 1075u) == 50u);
    assert_output(led_core_get_output(&core, 1124u), LED_CORE_RED_GREEN_OFF, true);
    assert_output(led_core_get_output(&core, 1125u), LED_CORE_RED_GREEN_OFF, false);
}

static void test_period_clamp_and_next_transition(void)
{
    led_core_t core;

    led_core_init(&core, 0u);
    led_core_start_startup(&core, 0u);
    assert(led_core_next_transition_delay_ms(&core, 0u) == 250u);
    assert(led_core_next_transition_delay_ms(&core, 249u) == 1u);

    led_core_init(&core, 3000u);
    led_core_set_blink(&core, LED_SYS, 1u, 3000u);
    assert(led_core_next_transition_delay_ms(&core, 3000u) == 50u);
    assert(led_core_next_transition_delay_ms(&core, 3049u) == 1u);

    led_core_set_off(&core, LED_SYS, 3050u);
    assert(led_core_next_transition_delay_ms(&core, 3050u) == UINT32_MAX);
}

int main(void)
{
    test_startup_sequence_and_retained_request();
    test_request_issued_during_startup_is_retained();
    test_delayed_manager_does_not_skip_startup_states();
    test_startup_deadline_wraps_without_replaying();
    test_logical_mapping_and_red_priority();
    test_red_blink_reveals_green_or_off();
    test_upper_period_clamp();
    test_repeated_blink_request_resets_phase();
    test_period_clamp_and_next_transition();
    return 0;
}

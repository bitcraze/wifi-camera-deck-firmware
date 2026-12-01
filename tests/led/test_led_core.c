#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

#include "led_core.h"

static void assert_output(led_core_output_t output,
                          led_core_red_green_t red_green,
                          bool orange_on)
{
    assert(output.red_green == red_green);
    assert(output.orange_on == orange_on);
}

static led_core_snapshot_t snapshot_of(wifi_conn_state_t wifi_state,
                                       bool camera_capturing,
                                       mjpegstreamer_state_t streamer_state)
{
    led_core_snapshot_t snapshot = { wifi_state, camera_capturing, streamer_state };
    return snapshot;
}

/* A snapshot that leaves the orange LED off. */
static led_core_snapshot_t wifi_only(wifi_conn_state_t wifi_state)
{
    return snapshot_of(wifi_state, false, MJPEGSTREAMER_STATE_FAILED);
}

/* A snapshot that leaves the red/green LED off: an unknown WiFi state. */
static led_core_snapshot_t streaming_only(bool camera_capturing,
                                          mjpegstreamer_state_t streamer_state)
{
    return snapshot_of((wifi_conn_state_t)99, camera_capturing, streamer_state);
}

/* Checks a blink from its phase start at start_ms: on_ms on, then off_ms off,
 * for two periods, and the delays to the transitions. */
static void assert_red_green_blink(const led_core_t *core, led_core_red_green_t color,
                                   uint32_t start_ms, uint32_t on_ms, uint32_t off_ms)
{
    for (uint32_t period = 0u; period < 2u; period++) {
        uint32_t t = start_ms + period * (on_ms + off_ms);
        assert(led_core_get_output(core, t).red_green == color);
        assert(led_core_next_transition_delay_ms(core, t) <= on_ms);
        assert(led_core_get_output(core, t + on_ms - 1u).red_green == color);
        assert(led_core_get_output(core, t + on_ms).red_green == LED_CORE_RED_GREEN_OFF);
        assert(led_core_get_output(core, t + on_ms + off_ms - 1u).red_green ==
               LED_CORE_RED_GREEN_OFF);
    }
}

static void assert_orange_blink(const led_core_t *core, uint32_t start_ms,
                               uint32_t on_ms, uint32_t off_ms)
{
    for (uint32_t period = 0u; period < 2u; period++) {
        uint32_t t = start_ms + period * (on_ms + off_ms);
        assert(led_core_get_output(core, t).orange_on);
        assert(led_core_get_output(core, t + on_ms - 1u).orange_on);
        assert(!led_core_get_output(core, t + on_ms).orange_on);
        assert(!led_core_get_output(core, t + on_ms + off_ms - 1u).orange_on);
    }
}

static void test_startup_sequence_and_retained_state(void)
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
    led_core_snapshot_t snapshot = wifi_only(WIFI_CONN_STATE_GOT_IP);
    uint32_t now_ms = 1000u;

    led_core_init(&core, 0u);
    led_core_update(&core, &snapshot, 100u);
    led_core_start_startup(&core, now_ms);

    for (uint32_t step = 0u; step < 12u; step++) {
        assert_output(led_core_get_output(&core, now_ms),
                      expected[step].red_green,
                      expected[step].orange_on);
        led_core_advance(&core, now_ms + 249u);
        assert_output(led_core_get_output(&core, now_ms + 249u),
                      expected[step].red_green,
                      expected[step].orange_on);
        now_ms += 250u;
        led_core_advance(&core, now_ms);
    }

    assert_output(led_core_get_output(&core, now_ms), LED_CORE_GREEN, false);
}

static void test_state_read_during_startup_is_retained(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot = streaming_only(true, MJPEGSTREAMER_STATE_STREAMING);

    led_core_init(&core, 0u);
    led_core_start_startup(&core, 1000u);
    led_core_update(&core, &snapshot, 1100u);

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

static void test_red_green_shows_wifi_state(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot;

    led_core_init(&core, 0u);
    assert_output(led_core_get_output(&core, 1000u), LED_CORE_RED_GREEN_OFF, false);

    snapshot = wifi_only(WIFI_CONN_STATE_DISCONNECTED);
    led_core_update(&core, &snapshot, 1000u);
    assert_red_green_blink(&core, LED_CORE_GREEN, 1000u, 100u, 900u);

    snapshot = wifi_only(WIFI_CONN_STATE_CONNECTING);
    led_core_update(&core, &snapshot, 5000u);
    assert_red_green_blink(&core, LED_CORE_GREEN, 5000u, 500u, 500u);

    snapshot = wifi_only(WIFI_CONN_STATE_CONNECTED);
    led_core_update(&core, &snapshot, 5100u);
    assert_red_green_blink(&core, LED_CORE_GREEN, 5000u, 500u, 500u);

    snapshot = wifi_only(WIFI_CONN_STATE_GOT_IP);
    led_core_update(&core, &snapshot, 9000u);
    assert_output(led_core_get_output(&core, 9000u), LED_CORE_GREEN, false);
    assert_output(led_core_get_output(&core, 12345u), LED_CORE_GREEN, false);
    assert(led_core_next_transition_delay_ms(&core, 9000u) == UINT32_MAX);

    snapshot = wifi_only(WIFI_CONN_STATE_FAILED);
    led_core_update(&core, &snapshot, 13000u);
    assert_output(led_core_get_output(&core, 13000u), LED_CORE_RED, false);
    assert_output(led_core_get_output(&core, 20000u), LED_CORE_RED, false);
    assert(led_core_next_transition_delay_ms(&core, 13000u) == UINT32_MAX);
}

static void test_red_green_ignores_streaming(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot =
        snapshot_of(WIFI_CONN_STATE_GOT_IP, true, MJPEGSTREAMER_STATE_FAILED);

    led_core_init(&core, 0u);
    led_core_update(&core, &snapshot, 1000u);
    assert(led_core_get_output(&core, 1000u).red_green == LED_CORE_GREEN);

    snapshot.streamer_state = MJPEGSTREAMER_STATE_STREAMING;
    led_core_update(&core, &snapshot, 1100u);
    assert(led_core_get_output(&core, 1100u).red_green == LED_CORE_GREEN);
}

static void test_orange_shows_streaming(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot;

    led_core_init(&core, 0u);

    /* Not ready */
    snapshot = streaming_only(false, MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK);
    led_core_update(&core, &snapshot, 1000u);
    assert_orange_blink(&core, 1000u, 100u, 900u);
    snapshot = streaming_only(true, MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK);
    led_core_update(&core, &snapshot, 1100u);
    assert_orange_blink(&core, 1000u, 100u, 900u);
    snapshot = streaming_only(false, MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);
    led_core_update(&core, &snapshot, 1200u);
    assert_orange_blink(&core, 1000u, 100u, 900u);

    /* Ready to stream */
    snapshot = streaming_only(true, MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);
    led_core_update(&core, &snapshot, 5000u);
    assert_orange_blink(&core, 5000u, 500u, 500u);

    /* Streaming */
    snapshot = streaming_only(true, MJPEGSTREAMER_STATE_STREAMING);
    led_core_update(&core, &snapshot, 9000u);
    assert_output(led_core_get_output(&core, 9000u), LED_CORE_RED_GREEN_OFF, true);
    assert_output(led_core_get_output(&core, 9999u), LED_CORE_RED_GREEN_OFF, true);
    snapshot = streaming_only(false, MJPEGSTREAMER_STATE_STREAMING);
    led_core_update(&core, &snapshot, 10000u);
    assert_output(led_core_get_output(&core, 10000u), LED_CORE_RED_GREEN_OFF, true);

    /* Failed applies first */
    snapshot = streaming_only(true, MJPEGSTREAMER_STATE_FAILED);
    led_core_update(&core, &snapshot, 11000u);
    assert_output(led_core_get_output(&core, 11000u), LED_CORE_RED_GREEN_OFF, false);
    assert_output(led_core_get_output(&core, 11500u), LED_CORE_RED_GREEN_OFF, false);
    assert(led_core_next_transition_delay_ms(&core, 11000u) == UINT32_MAX);
}

static void test_leds_are_independent(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot =
        snapshot_of(WIFI_CONN_STATE_FAILED, true, MJPEGSTREAMER_STATE_STREAMING);

    led_core_init(&core, 0u);
    led_core_update(&core, &snapshot, 1000u);
    assert_output(led_core_get_output(&core, 1000u), LED_CORE_RED, true);

    snapshot = snapshot_of(WIFI_CONN_STATE_DISCONNECTED, true,
                           MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);
    led_core_update(&core, &snapshot, 2000u);
    assert_output(led_core_get_output(&core, 2000u), LED_CORE_GREEN, true);
    assert_output(led_core_get_output(&core, 2100u), LED_CORE_RED_GREEN_OFF, true);
    assert_output(led_core_get_output(&core, 2500u), LED_CORE_RED_GREEN_OFF, false);
    assert_output(led_core_get_output(&core, 3000u), LED_CORE_GREEN, true);
}

static void test_unchanged_state_keeps_blink_phase(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot = streaming_only(true, MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);

    led_core_init(&core, 0u);
    led_core_update(&core, &snapshot, 1000u);
    assert_output(led_core_get_output(&core, 1600u), LED_CORE_RED_GREEN_OFF, false);

    /* Polled again in the off phase: the phase is kept. */
    led_core_update(&core, &snapshot, 1600u);
    assert_output(led_core_get_output(&core, 1600u), LED_CORE_RED_GREEN_OFF, false);
    assert(led_core_next_transition_delay_ms(&core, 1600u) == 400u);
    assert_output(led_core_get_output(&core, 2000u), LED_CORE_RED_GREEN_OFF, true);

    /* A changed effect restarts the phase. */
    snapshot = streaming_only(false, MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);
    led_core_update(&core, &snapshot, 2600u);
    assert_output(led_core_get_output(&core, 2600u), LED_CORE_RED_GREEN_OFF, true);
    assert(led_core_next_transition_delay_ms(&core, 2600u) == 100u);
}

static void test_next_transition_with_separate_on_and_off_times(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot = wifi_only(WIFI_CONN_STATE_DISCONNECTED);

    led_core_init(&core, 0u);
    led_core_start_startup(&core, 0u);
    assert(led_core_next_transition_delay_ms(&core, 0u) == 250u);
    assert(led_core_next_transition_delay_ms(&core, 249u) == 1u);

    led_core_init(&core, 3000u);
    assert(led_core_next_transition_delay_ms(&core, 3000u) == UINT32_MAX);

    led_core_update(&core, &snapshot, 3000u);
    assert(led_core_next_transition_delay_ms(&core, 3000u) == 100u);
    assert(led_core_next_transition_delay_ms(&core, 3099u) == 1u);
    assert(led_core_next_transition_delay_ms(&core, 3100u) == 900u);
    assert(led_core_next_transition_delay_ms(&core, 3999u) == 1u);
    assert(led_core_next_transition_delay_ms(&core, 4000u) == 100u);

    /* The nearest transition of the two LEDs. */
    snapshot = snapshot_of(WIFI_CONN_STATE_DISCONNECTED, true,
                           MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);
    led_core_update(&core, &snapshot, 3200u);
    assert(led_core_next_transition_delay_ms(&core, 3200u) == 500u);
    assert(led_core_next_transition_delay_ms(&core, 3900u) == 100u);
}

static void test_blink_wraps_with_the_clock(void)
{
    led_core_t core;
    uint32_t start_ms = UINT32_MAX - 49u;
    led_core_snapshot_t snapshot = wifi_only(WIFI_CONN_STATE_DISCONNECTED);

    led_core_init(&core, start_ms);
    led_core_update(&core, &snapshot, start_ms);
    assert(led_core_get_output(&core, start_ms).red_green == LED_CORE_GREEN);
    assert(led_core_get_output(&core, 49u).red_green == LED_CORE_GREEN);
    assert(led_core_get_output(&core, 50u).red_green == LED_CORE_RED_GREEN_OFF);
    assert(led_core_next_transition_delay_ms(&core, 50u) == 900u);
}

int main(void)
{
    test_startup_sequence_and_retained_state();
    test_state_read_during_startup_is_retained();
    test_delayed_manager_does_not_skip_startup_states();
    test_startup_deadline_wraps_without_replaying();
    test_red_green_shows_wifi_state();
    test_red_green_ignores_streaming();
    test_orange_shows_streaming();
    test_leds_are_independent();
    test_unchanged_state_keeps_blink_phase();
    test_next_transition_with_separate_on_and_off_times();
    test_blink_wraps_with_the_clock();
    return 0;
}

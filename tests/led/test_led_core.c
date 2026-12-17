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

/* For the tests: connected, and the network has an address. */
#define WIFI_GOT_IP ((wifi_conn_state_t)100)

static led_core_snapshot_t snapshot_of(wifi_conn_state_t wifi_state,
                                       bool camera_capturing,
                                       mjpegstreamer_state_t streamer_state)
{
    const bool got_ip = wifi_state == WIFI_GOT_IP;
    led_core_snapshot_t snapshot = {
        false, got_ip ? WIFI_CONN_STATE_CONNECTED : wifi_state,
        camera_capturing ? CAMERA_STATE_CAPTURING : CAMERA_STATE_STARTING,
        streamer_state, got_ip,
    };
    return snapshot;
}

/* A system that is not ready, with the WiFi in the given state. */
static led_core_snapshot_t wifi_only(wifi_conn_state_t wifi_state)
{
    return snapshot_of(wifi_state, false, MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK);
}

/* A snapshot that leaves the orange LED off: an unknown WiFi state. */
static led_core_snapshot_t system_only(bool camera_capturing,
                                       mjpegstreamer_state_t streamer_state)
{
    return snapshot_of((wifi_conn_state_t)99, camera_capturing, streamer_state);
}

/* Checks a blink with a period starting at start_ms: on_ms on, then off_ms
 * off, for two periods, and the delays to the transitions. */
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

static void test_init_turns_both_leds_off(void)
{
    led_core_t core;

    led_core_init(&core);
    assert_output(led_core_get_output(&core, 0u), LED_CORE_RED_GREEN_OFF, false);
    assert_output(led_core_get_output(&core, 1234u), LED_CORE_RED_GREEN_OFF, false);
    assert(led_core_next_transition_delay_ms(&core, 0u) == UINT32_MAX);
}

static void test_startup_sequence(void)
{
    assert(LED_CORE_STARTUP_SEQUENCE_STEP_COUNT == 4u);
    assert(LED_CORE_STARTUP_SEQUENCE_STEP_MS == 500u);

    /* Green, orange, red, each on its own, then all off. */
    assert_output(led_core_startup_sequence_output(0u), LED_CORE_GREEN, false);
    assert_output(led_core_startup_sequence_output(1u), LED_CORE_RED_GREEN_OFF, true);
    assert_output(led_core_startup_sequence_output(2u), LED_CORE_RED, false);
    assert_output(led_core_startup_sequence_output(3u), LED_CORE_RED_GREEN_OFF, false);

    /* All off past the last step. */
    assert_output(led_core_startup_sequence_output(4u), LED_CORE_RED_GREEN_OFF, false);
    assert_output(led_core_startup_sequence_output(UINT32_MAX), LED_CORE_RED_GREEN_OFF, false);
}

static void test_system_init_failure_pattern(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot =
        snapshot_of(WIFI_GOT_IP, true, MJPEGSTREAMER_STATE_STREAMING);

    snapshot.system_init_failed = true;
    led_core_init(&core);
    led_core_update(&core, &snapshot);
    assert_red_green_blink(&core, LED_CORE_RED, 1000u, 250u, 250u);
    for (uint32_t t = 1000u; t < 2000u; t += 50u) {
        assert(!led_core_get_output(&core, t).orange_on);
    }

    /* Applies before the error states. */
    snapshot = snapshot_of(WIFI_CONN_STATE_FAILED, false, MJPEGSTREAMER_STATE_FAILED);
    snapshot.system_init_failed = true;
    snapshot.camera_state = CAMERA_STATE_ERROR;
    led_core_update(&core, &snapshot);
    assert_red_green_blink(&core, LED_CORE_RED, 1000u, 250u, 250u);
    assert(!led_core_get_output(&core, 1000u).orange_on);
}

static void test_orange_shows_wifi_state(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot;

    led_core_init(&core);

    snapshot = wifi_only(WIFI_CONN_STATE_IDLE);
    led_core_update(&core, &snapshot);
    assert_orange_blink(&core, 1000u, 100u, 900u);

    snapshot = wifi_only(WIFI_CONN_STATE_CONNECTING);
    led_core_update(&core, &snapshot);
    assert_orange_blink(&core, 5000u, 500u, 500u);

    snapshot = wifi_only(WIFI_CONN_STATE_CONNECTED);
    led_core_update(&core, &snapshot);
    assert_orange_blink(&core, 5000u, 500u, 500u);

    snapshot = wifi_only(WIFI_CONN_STATE_FAILED);
    led_core_update(&core, &snapshot);
    assert_orange_blink(&core, 5000u, 500u, 500u);

    snapshot = wifi_only(WIFI_GOT_IP);
    led_core_update(&core, &snapshot);
    assert(led_core_get_output(&core, 9000u).orange_on);
    assert(led_core_get_output(&core, 12345u).orange_on);
}

static void test_red_green_shows_system_state(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot;

    led_core_init(&core);

    /* Not ready */
    snapshot = system_only(false, MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK);
    led_core_update(&core, &snapshot);
    assert_red_green_blink(&core, LED_CORE_GREEN, 2000u, 100u, 1900u);
    snapshot = system_only(true, MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK);
    led_core_update(&core, &snapshot);
    assert_red_green_blink(&core, LED_CORE_GREEN, 2000u, 100u, 1900u);
    snapshot = system_only(false, MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);
    snapshot.network_ready = true;
    led_core_update(&core, &snapshot);
    assert_red_green_blink(&core, LED_CORE_GREEN, 2000u, 100u, 1900u);
    snapshot = system_only(true, MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);
    led_core_update(&core, &snapshot);
    assert_red_green_blink(&core, LED_CORE_GREEN, 2000u, 100u, 1900u);

    /* Ready to stream */
    snapshot = system_only(true, MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);
    snapshot.network_ready = true;
    led_core_update(&core, &snapshot);
    assert_red_green_blink(&core, LED_CORE_GREEN, 5000u, 500u, 500u);

    /* Streaming */
    snapshot = system_only(true, MJPEGSTREAMER_STATE_STREAMING);
    led_core_update(&core, &snapshot);
    assert_output(led_core_get_output(&core, 9000u), LED_CORE_GREEN, false);
    assert_output(led_core_get_output(&core, 9999u), LED_CORE_GREEN, false);
    assert(led_core_next_transition_delay_ms(&core, 9000u) == UINT32_MAX);
}

/* The WiFi was disconnected on request while the deck waited for a client:
 * the link is idle and the network down, but the streamer task is still
 * blocked waiting for a client registration, so its state still reads
 * waiting for client. Without an address the deck is not ready. */
static void test_not_ready_after_disconnect_while_waiting_for_client(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot =
        snapshot_of(WIFI_CONN_STATE_IDLE, true, MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);

    led_core_init(&core);
    led_core_update(&core, &snapshot);
    assert_red_green_blink(&core, LED_CORE_GREEN, 2000u, 100u, 1900u);
    assert_orange_blink(&core, 2000u, 100u, 900u);
}

static void test_red_green_errors(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot;

    led_core_init(&core);

    /* WiFi failed, trying to reconnect */
    snapshot = snapshot_of(WIFI_CONN_STATE_FAILED, true, MJPEGSTREAMER_STATE_STREAMING);
    led_core_update(&core, &snapshot);
    assert(led_core_get_output(&core, 1000u).red_green == LED_CORE_RED);
    assert(led_core_get_output(&core, 1700u).red_green == LED_CORE_RED);

    /* No camera sensor */
    snapshot = snapshot_of(WIFI_GOT_IP, false,
                           MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);
    snapshot.camera_state = CAMERA_STATE_ERROR;
    led_core_update(&core, &snapshot);
    assert(led_core_get_output(&core, 1000u).red_green == LED_CORE_RED);
    assert(led_core_get_output(&core, 1700u).red_green == LED_CORE_RED);

    /* Stream failed */
    snapshot = snapshot_of(WIFI_GOT_IP, true, MJPEGSTREAMER_STATE_FAILED);
    led_core_update(&core, &snapshot);
    assert_output(led_core_get_output(&core, 1000u), LED_CORE_RED, true);
    assert_output(led_core_get_output(&core, 1700u), LED_CORE_RED, true);

    /* Back to green when the error ends */
    snapshot = snapshot_of(WIFI_GOT_IP, true, MJPEGSTREAMER_STATE_STREAMING);
    led_core_update(&core, &snapshot);
    assert(led_core_get_output(&core, 1000u).red_green == LED_CORE_GREEN);
}

static void test_leds_are_independent(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot =
        snapshot_of(WIFI_CONN_STATE_IDLE, true, MJPEGSTREAMER_STATE_STREAMING);

    led_core_init(&core);
    led_core_update(&core, &snapshot);
    assert_output(led_core_get_output(&core, 2000u), LED_CORE_GREEN, true);
    assert_output(led_core_get_output(&core, 2100u), LED_CORE_GREEN, false);

    snapshot = snapshot_of(WIFI_GOT_IP, false,
                           MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK);
    led_core_update(&core, &snapshot);
    assert_output(led_core_get_output(&core, 2000u), LED_CORE_GREEN, true);
    assert_output(led_core_get_output(&core, 2100u), LED_CORE_RED_GREEN_OFF, true);
}

static void test_blinks_share_one_time_base(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot =
        snapshot_of(WIFI_CONN_STATE_CONNECTING, true, MJPEGSTREAMER_STATE_WAITING_FOR_CLIENT);

    /* Not a real state: it gives both LEDs the same 500/500 ms blink. */
    snapshot.network_ready = true;
    led_core_init(&core);
    led_core_update(&core, &snapshot);
    for (uint32_t t = 0u; t < 3000u; t += 50u) {
        led_core_output_t output = led_core_get_output(&core, t);
        assert((output.red_green == LED_CORE_GREEN) == output.orange_on);
    }

    /* A blink keeps its phase when the state is read again. */
    led_core_update(&core, &snapshot);
    assert_output(led_core_get_output(&core, 1600u), LED_CORE_RED_GREEN_OFF, false);
    assert(led_core_next_transition_delay_ms(&core, 1600u) == 400u);
    assert_output(led_core_get_output(&core, 2000u), LED_CORE_GREEN, true);
}

static void test_next_transition_with_separate_on_and_off_times(void)
{
    led_core_t core;
    led_core_snapshot_t snapshot = system_only(false, MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK);

    led_core_init(&core);
    led_core_update(&core, &snapshot);
    assert(led_core_next_transition_delay_ms(&core, 4000u) == 100u);
    assert(led_core_next_transition_delay_ms(&core, 4099u) == 1u);
    assert(led_core_next_transition_delay_ms(&core, 4100u) == 1900u);
    assert(led_core_next_transition_delay_ms(&core, 5999u) == 1u);
    assert(led_core_next_transition_delay_ms(&core, 6000u) == 100u);

    /* The nearest transition of the two LEDs. */
    snapshot = snapshot_of(WIFI_CONN_STATE_CONNECTING, false,
                           MJPEGSTREAMER_STATE_WAITING_FOR_NETWORK);
    led_core_update(&core, &snapshot);
    assert(led_core_next_transition_delay_ms(&core, 3200u) == 300u);
    assert(led_core_next_transition_delay_ms(&core, 3900u) == 100u);
}

int main(void)
{
    test_init_turns_both_leds_off();
    test_startup_sequence();
    test_system_init_failure_pattern();
    test_orange_shows_wifi_state();
    test_red_green_shows_system_state();
    test_not_ready_after_disconnect_while_waiting_for_client();
    test_red_green_errors();
    test_leds_are_independent();
    test_blinks_share_one_time_base();
    test_next_transition_with_separate_on_and_off_times();
    return 0;
}

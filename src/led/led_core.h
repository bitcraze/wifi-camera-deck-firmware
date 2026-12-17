#ifndef CAMERA_DECK_LED_CORE_H
#define CAMERA_DECK_LED_CORE_H

/* The LED decision logic: turns a snapshot of the states shown by the LEDs
 * into the pattern of each LED, and the patterns into the LED output at a
 * given time. Independent of the hardware and of FreeRTOS. */

#include <stdbool.h>
#include <stdint.h>

#include "camera.h"
#include "mjpegstreamer.h"
#include "wifi.h"

/* The red/green LED, one tri-state pin: red and green are never on at the
 * same time. */
typedef enum {
    LED_CORE_RED_GREEN_OFF,
    LED_CORE_RED,
    LED_CORE_GREEN,
} led_core_red_green_t;

typedef struct {
    led_core_red_green_t red_green;
    bool orange_on;
} led_core_output_t;

/* The states shown by the LEDs. */
typedef struct {
    /* A module failed to initialize. Applies before all other states. */
    bool system_init_failed;
    wifi_conn_state_t wifi_state;
    camera_state_t camera_state;
    mjpegstreamer_state_t streamer_state;
    bool network_ready; /* the deck has an IPv4 address */
} led_core_snapshot_t;

typedef enum {
    LED_CORE_EFFECT_OFF,
    LED_CORE_EFFECT_ON,
    LED_CORE_EFFECT_BLINK,
} led_core_effect_t;

/* A blink is on for the first on_ms of each period of on_ms + off_ms. All
 * periods start at time 0, so blinks with the same period are in phase on
 * both LEDs. */
typedef struct {
    led_core_effect_t effect;
    uint32_t on_ms;  /* blink only */
    uint32_t off_ms; /* blink only */
} led_core_pattern_t;

typedef struct {
    led_core_pattern_t red_green;
    led_core_red_green_t red_green_color; /* the color shown when lit */
    led_core_pattern_t orange;
} led_core_t;

/* The startup sequence: green, orange, red, each on its own, then all off, so
 * that a user can check that all LEDs emit light. Each step lasts
 * LED_CORE_STARTUP_SEQUENCE_STEP_MS. */
#define LED_CORE_STARTUP_SEQUENCE_STEP_COUNT 4u
#define LED_CORE_STARTUP_SEQUENCE_STEP_MS    500u

/* The output of a step of the startup sequence; all off past the last step. */
led_core_output_t led_core_startup_sequence_output(uint32_t step);

/* Both LEDs off. */
void led_core_init(led_core_t *core);
/* Sets the pattern of each LED from the snapshot. */
void led_core_update(led_core_t *core, const led_core_snapshot_t *snapshot);
led_core_output_t led_core_get_output(const led_core_t *core, uint32_t now_ms);
/* The time to the next change of the output, UINT32_MAX if there is none. */
uint32_t led_core_next_transition_delay_ms(const led_core_t *core, uint32_t now_ms);

#endif /* CAMERA_DECK_LED_CORE_H */

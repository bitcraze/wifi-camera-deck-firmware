#ifndef CAMERA_DECK_LED_CORE_H
#define CAMERA_DECK_LED_CORE_H

/* The LED decision logic: turns a snapshot of the states shown by the LEDs
 * into the effect of each LED, and the effects into the LED output at a
 * given time. Independent of the hardware and of FreeRTOS. */

#include <stdbool.h>
#include <stdint.h>

#include "mjpegstreamer.h"
#include "wifi.h"

#define LED_CORE_STARTUP_STEP_MS 250u
#define LED_CORE_STARTUP_STEP_COUNT 12u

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
    wifi_conn_state_t wifi_state;
    bool camera_capturing;
    mjpegstreamer_state_t streamer_state;
} led_core_snapshot_t;

typedef enum {
    LED_CORE_EFFECT_OFF,
    LED_CORE_EFFECT_ON,
    LED_CORE_EFFECT_BLINK,
} led_core_effect_t;

typedef struct {
    led_core_effect_t effect;
    uint32_t on_ms;  /* blink only */
    uint32_t off_ms; /* blink only */
} led_core_pattern_t;

typedef struct {
    led_core_pattern_t pattern;
    uint32_t phase_started_ms;
} led_core_channel_t;

typedef struct {
    led_core_channel_t red_green;
    led_core_red_green_t red_green_color; /* the color shown when lit */
    led_core_channel_t orange;
    bool startup_active;
    uint8_t startup_step;
    uint32_t startup_next_transition_ms;
} led_core_t;

void led_core_init(led_core_t *core, uint32_t now_ms);
void led_core_start_startup(led_core_t *core, uint32_t now_ms);
void led_core_advance(led_core_t *core, uint32_t now_ms);
/* Sets the effect of each LED from the snapshot. A blink keeps its phase as
 * long as the effect is unchanged. */
void led_core_update(led_core_t *core, const led_core_snapshot_t *snapshot, uint32_t now_ms);
led_core_output_t led_core_get_output(const led_core_t *core, uint32_t now_ms);
/* The time to the next change of the output, UINT32_MAX if there is none. */
uint32_t led_core_next_transition_delay_ms(const led_core_t *core, uint32_t now_ms);

#endif /* CAMERA_DECK_LED_CORE_H */

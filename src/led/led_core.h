#ifndef CAMERA_DECK_LED_CORE_H
#define CAMERA_DECK_LED_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "led.h"

#define LED_CORE_BLINK_PERIOD_MS_MIN 100u
#define LED_CORE_BLINK_PERIOD_MS_MAX 10000u
#define LED_CORE_STARTUP_STEP_MS 250u
#define LED_CORE_STARTUP_STEP_COUNT 12u

typedef enum {
    LED_CORE_RED_GREEN_OFF,
    LED_CORE_RED,
    LED_CORE_GREEN,
} led_core_red_green_t;

typedef struct {
    led_core_red_green_t red_green;
    bool blue_on;
} led_core_output_t;

typedef enum {
    LED_CORE_EFFECT_OFF,
    LED_CORE_EFFECT_ON,
    LED_CORE_EFFECT_BLINK,
} led_core_effect_t;

typedef struct {
    led_core_effect_t effect;
    uint32_t period_ms;
    uint32_t phase_started_ms;
} led_core_channel_t;

typedef struct {
    led_core_channel_t channels[LED_COUNT];
    bool startup_active;
    uint8_t startup_step;
    uint32_t startup_next_transition_ms;
} led_core_t;

void led_core_init(led_core_t *core, uint32_t now_ms);
void led_core_start_startup(led_core_t *core, uint32_t now_ms);
void led_core_advance(led_core_t *core, uint32_t now_ms);
void led_core_set_on(led_core_t *core, led_id_t id, uint32_t now_ms);
void led_core_set_off(led_core_t *core, led_id_t id, uint32_t now_ms);
void led_core_set_blink(led_core_t *core, led_id_t id, uint32_t period_ms, uint32_t now_ms);
led_core_output_t led_core_get_output(const led_core_t *core, uint32_t now_ms);
uint32_t led_core_next_transition_delay_ms(const led_core_t *core, uint32_t now_ms);

#endif /* CAMERA_DECK_LED_CORE_H */

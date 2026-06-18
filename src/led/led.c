/*
 * LED module
 *
 * Requirements
 * ------------
 * - Independent control of each LED: setting one LED does not affect others.
 * - Three effects: off, solid on, blink with a caller-supplied period in ms.
 * - Setting an effect always replaces the current effect immediately.
 * - Extendable: adding a new LED requires one new enum value in led.h and one
 *   new entry in the pin table below.
 *
 * Design
 * ------
 * One FreeRTOS task per LED.
 *   True independence requires that each LED can block on its own timing
 *   without coupling to other LEDs. Stack cost is ~680 bytes per LED against
 *   a 100 KB heap.
 *
 * Task notifications for immediate effect.
 *   led_set_* writes new state under a critical section and calls xTaskNotify
 *   to abort the LED task's current xTaskNotifyWait. This ensures a state
 *   change takes effect within one tick.
 *
 * Enum-based API (led_id_t).
 *   Callers identify LEDs by logical name.
 */

#include "led.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include <stdio.h>
#include "task.h"
#include "qcc74x_gpio.h"

#define LED_BLINK_PERIOD_MS_MIN 100U
#define LED_BLINK_PERIOD_MS_MAX 10000U

typedef enum {
    LED_EFFECT_OFF,
    LED_EFFECT_ON,
    LED_EFFECT_BLINK,
} led_effect_t;

typedef struct {
    uint8_t      pin;
    led_effect_t effect;
    uint32_t     period_ms;
    TaskHandle_t task_handle;
} led_t;

static const uint8_t led_pins[LED_COUNT] = {
    [LED_AP]  = GPIO_PIN_3,
    [LED_SYS] = GPIO_PIN_14,
    [LED_SRV] = GPIO_PIN_15,
};

static struct qcc74x_device_s *gpio;
static led_t leds[LED_COUNT];

static void led_task(void *pvParameters)
{
    led_t *led = (led_t *)pvParameters;

    while (1) {
        led_effect_t effect    = led->effect;
        uint32_t     period_ms = led->period_ms;

        switch (effect) {
            case LED_EFFECT_OFF:
                qcc74x_gpio_reset(gpio, led->pin);
                xTaskNotifyWait(0, 0xFFFFFFFFUL, NULL, portMAX_DELAY);
                break;
            case LED_EFFECT_ON:
                qcc74x_gpio_set(gpio, led->pin);
                xTaskNotifyWait(0, 0xFFFFFFFFUL, NULL, portMAX_DELAY);
                break;
            case LED_EFFECT_BLINK:
                /* Begin blinking cycle */
                qcc74x_gpio_set(gpio, led->pin);
                BaseType_t is_notification_received = xTaskNotifyWait(0, 0xFFFFFFFFUL, NULL, pdMS_TO_TICKS(period_ms / 2));
                if (is_notification_received) {
                    break;
                }
                else {
                    /* Complete blinking cycle */
                    qcc74x_gpio_reset(gpio, led->pin);
                    xTaskNotifyWait(0, 0xFFFFFFFFUL, NULL, pdMS_TO_TICKS(period_ms / 2));
                    break;
                }
        }
    }
}

void led_init(void)
{
    gpio = qcc74x_device_get_by_name("gpio");
    for (led_id_t id = 0; id < LED_COUNT; id++) {
        leds[id].pin         = led_pins[id];
        leds[id].effect      = LED_EFFECT_OFF;
        leds[id].period_ms   = 0;
        leds[id].task_handle = NULL;
        qcc74x_gpio_init(gpio, led_pins[id], GPIO_OUTPUT | GPIO_PULLDOWN | GPIO_SMT_EN | GPIO_DRV_0);
    }
}

void led_start(void)
{
    for (led_id_t id = 0; id < LED_COUNT; id++) {
        char task_name[16];
        snprintf(task_name, sizeof(task_name), "led_task_%d", id);
        xTaskCreate(led_task, task_name, configMINIMAL_STACK_SIZE, &leds[id], TASK_PRIORITY_LED, &leds[id].task_handle);
    }
}

void led_set_on(led_id_t id)
{
    taskENTER_CRITICAL(); /* Guarantees write will happen before notify */
    leds[id].effect = LED_EFFECT_ON;
    taskEXIT_CRITICAL();
    xTaskNotify(leds[id].task_handle, 0, eNoAction);
}

void led_set_off(led_id_t id)
{
    taskENTER_CRITICAL(); /* Guarantees write will happen before notify */
    leds[id].effect = LED_EFFECT_OFF;
    taskEXIT_CRITICAL();
    xTaskNotify(leds[id].task_handle, 0, eNoAction);
}

void led_set_blink(led_id_t id, uint32_t period_ms)
{
    /* Clamp input */
    if (period_ms < LED_BLINK_PERIOD_MS_MIN) {
        period_ms = LED_BLINK_PERIOD_MS_MIN;
    }
    else if (period_ms > LED_BLINK_PERIOD_MS_MAX) {
        period_ms = LED_BLINK_PERIOD_MS_MAX;
    }

    taskENTER_CRITICAL(); /* Ensures callers get desired behaviour, if tasks of different priority call the function at the same time */
    leds[id].effect    = LED_EFFECT_BLINK;
    leds[id].period_ms = period_ms;
    taskEXIT_CRITICAL();
    xTaskNotify(leds[id].task_handle, 0, eNoAction);
}

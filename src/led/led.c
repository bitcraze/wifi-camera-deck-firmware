#include "led.h"

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "app_config.h"
#include "board_pins.h"
#include "led_core.h"
#include "qcc74x_gpio.h"
#include "task.h"

static struct qcc74x_device_s *gpio;
static TaskHandle_t led_task_handle;
static led_core_t led_core;
static led_core_red_green_t applied_red_green;
static bool applied_blue;

static uint32_t led_now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void apply_red_green(led_core_red_green_t state)
{
    if (state == applied_red_green) {
        return;
    }

    switch (state) {
        case LED_CORE_RED:
            qcc74x_gpio_reset(gpio, CAMERA_DECK_LED_RED_GREEN_PIN);
            qcc74x_gpio_init(gpio,
                             CAMERA_DECK_LED_RED_GREEN_PIN,
                             GPIO_OUTPUT | GPIO_FLOAT | GPIO_SMT_EN | GPIO_DRV_0);
            break;
        case LED_CORE_GREEN:
            qcc74x_gpio_set(gpio, CAMERA_DECK_LED_RED_GREEN_PIN);
            qcc74x_gpio_init(gpio,
                             CAMERA_DECK_LED_RED_GREEN_PIN,
                             GPIO_OUTPUT | GPIO_FLOAT | GPIO_SMT_EN | GPIO_DRV_0);
            break;
        case LED_CORE_RED_GREEN_OFF:
        default:
            qcc74x_gpio_deinit(gpio, CAMERA_DECK_LED_RED_GREEN_PIN);
            break;
    }
    applied_red_green = state;
}

static void apply_blue(bool blue_on)
{
    if (blue_on == applied_blue) {
        return;
    }

    if (blue_on) {
        qcc74x_gpio_set(gpio, CAMERA_DECK_LED_BLUE_PIN);
    } else {
        qcc74x_gpio_reset(gpio, CAMERA_DECK_LED_BLUE_PIN);
    }
    applied_blue = blue_on;
}

static void led_task(void *context)
{
    (void)context;

    taskENTER_CRITICAL();
    led_core_start_startup(&led_core, led_now_ms());
    taskEXIT_CRITICAL();

    while (1) {
        led_core_output_t output;
        uint32_t delay_ms;
        TickType_t delay_ticks;
        uint32_t now_ms = led_now_ms();

        taskENTER_CRITICAL();
        led_core_advance(&led_core, now_ms);
        output = led_core_get_output(&led_core, now_ms);
        delay_ms = led_core_next_transition_delay_ms(&led_core, now_ms);
        taskEXIT_CRITICAL();

        apply_red_green(output.red_green);
        apply_blue(output.blue_on);

        if (delay_ms == UINT32_MAX) {
            delay_ticks = portMAX_DELAY;
        } else {
            delay_ticks = pdMS_TO_TICKS(delay_ms);
            if (delay_ticks == 0) {
                delay_ticks = 1;
            }
        }
        (void)xTaskNotifyWait(0, UINT32_MAX, NULL, delay_ticks);
    }
}

void led_init(void)
{
    gpio = qcc74x_device_get_by_name("gpio");
    led_task_handle = NULL;
    led_core_init(&led_core, 0u);

    qcc74x_gpio_deinit(gpio, CAMERA_DECK_LED_RED_GREEN_PIN);
    qcc74x_gpio_init(gpio,
                     CAMERA_DECK_LED_BLUE_PIN,
                     GPIO_OUTPUT | GPIO_PULLDOWN | GPIO_SMT_EN | GPIO_DRV_0);
    qcc74x_gpio_reset(gpio, CAMERA_DECK_LED_BLUE_PIN);
    applied_red_green = LED_CORE_RED_GREEN_OFF;
    applied_blue = false;
}

void led_start(void)
{
    if (xTaskCreate(led_task,
                    "led_manager",
                    configMINIMAL_STACK_SIZE,
                    NULL,
                    TASK_PRIORITY_LED,
                    &led_task_handle) != pdPASS) {
        while (1) {
        }
    }
}

void led_set_on(led_id_t id)
{
    TaskHandle_t task;

    taskENTER_CRITICAL();
    led_core_set_on(&led_core, id, led_now_ms());
    task = led_task_handle;
    taskEXIT_CRITICAL();
    if (task != NULL) {
        xTaskNotify(task, 0, eNoAction);
    }
}

void led_set_off(led_id_t id)
{
    TaskHandle_t task;

    taskENTER_CRITICAL();
    led_core_set_off(&led_core, id, led_now_ms());
    task = led_task_handle;
    taskEXIT_CRITICAL();
    if (task != NULL) {
        xTaskNotify(task, 0, eNoAction);
    }
}

void led_set_blink(led_id_t id, uint32_t period_ms)
{
    TaskHandle_t task;

    taskENTER_CRITICAL();
    led_core_set_blink(&led_core, id, period_ms, led_now_ms());
    task = led_task_handle;
    taskEXIT_CRITICAL();
    if (task != NULL) {
        xTaskNotify(task, 0, eNoAction);
    }
}

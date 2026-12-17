#include "led.h"

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "app_config.h"
#include "board_pins.h"
#include "camera.h"
#include "consoleservice.h"
#include "led_core.h"
#include "mjpegstreamer.h"
#include "qcc74x_gpio.h"
#include "task.h"
#include "network.h"
#include "wifi.h"

/* How often the states shown by the LEDs are read when no blink transition
 * comes sooner. */
#define LED_POLL_PERIOD_MS 100u

static struct qcc74x_device_s *gpio;
static led_core_t led_core;
static led_core_red_green_t applied_red_green;
static bool applied_orange;
static bool system_init_failed;

static uint32_t led_now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void read_snapshot(led_core_snapshot_t *snapshot)
{
    wifi_conn_state_t wifi_state;

    if (wifi_get_state(&wifi_state) != 0) {
        wifi_state = WIFI_CONN_STATE_IDLE;
    }
    snapshot->system_init_failed = system_init_failed;
    snapshot->wifi_state = wifi_state;
    snapshot->network_ready = network_get_ready();
    snapshot->camera_state = camera_get_state();
    snapshot->streamer_state = mjpegstreamer_get_state();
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

static void apply_orange(bool orange_on)
{
    if (orange_on == applied_orange) {
        return;
    }

    if (orange_on) {
        qcc74x_gpio_set(gpio, CAMERA_DECK_LED_ORANGE_PIN);
    } else {
        qcc74x_gpio_reset(gpio, CAMERA_DECK_LED_ORANGE_PIN);
    }
    applied_orange = orange_on;
}

static void run_startup_sequence(void)
{
    for (uint32_t step = 0u; step < LED_CORE_STARTUP_SEQUENCE_STEP_COUNT; step++) {
        led_core_output_t output = led_core_startup_sequence_output(step);

        apply_red_green(output.red_green);
        apply_orange(output.orange_on);
        vTaskDelay(pdMS_TO_TICKS(LED_CORE_STARTUP_SEQUENCE_STEP_MS));
    }
}

static void led_task(void *context)
{
    (void)context;

    run_startup_sequence();

    while (1) {
        led_core_snapshot_t snapshot;
        led_core_output_t output;
        uint32_t delay_ms;
        TickType_t delay_ticks;
        uint32_t now_ms;

        read_snapshot(&snapshot);
        now_ms = led_now_ms();
        led_core_update(&led_core, &snapshot);
        output = led_core_get_output(&led_core, now_ms);
        delay_ms = led_core_next_transition_delay_ms(&led_core, now_ms);

        apply_red_green(output.red_green);
        apply_orange(output.orange_on);

        if (delay_ms > LED_POLL_PERIOD_MS) {
            delay_ms = LED_POLL_PERIOD_MS;
        }
        delay_ticks = pdMS_TO_TICKS(delay_ms);
        if (delay_ticks == 0) {
            delay_ticks = 1;
        }
        vTaskDelay(delay_ticks);
    }
}

int32_t led_init(void)
{
    gpio = qcc74x_device_get_by_name("gpio");
    if (gpio == NULL) {
        CONSOLE_ERROR(SYS, "LED GPIO device not found");
        return -1;
    }
    led_core_init(&led_core);

    /* Green and orange solid on until the LED task applies its first output. */
    qcc74x_gpio_set(gpio, CAMERA_DECK_LED_RED_GREEN_PIN);
    qcc74x_gpio_init(gpio,
                     CAMERA_DECK_LED_RED_GREEN_PIN,
                     GPIO_OUTPUT | GPIO_FLOAT | GPIO_SMT_EN | GPIO_DRV_0);
    qcc74x_gpio_init(gpio,
                     CAMERA_DECK_LED_ORANGE_PIN,
                     GPIO_OUTPUT | GPIO_PULLDOWN | GPIO_SMT_EN | GPIO_DRV_0);
    qcc74x_gpio_set(gpio, CAMERA_DECK_LED_ORANGE_PIN);
    applied_red_green = LED_CORE_GREEN;
    applied_orange = true;

    if (xTaskCreate(led_task,
                    "led_manager",
                    configMINIMAL_STACK_SIZE,
                    NULL,
                    TASK_PRIORITY_LED,
                    NULL) != pdPASS) {
        CONSOLE_ERROR(SYS, "Failed to create led_manager task");
        return -1;
    }
    return 0;
}

void led_set_system_init_result(bool success)
{
    system_init_failed = !success;
}

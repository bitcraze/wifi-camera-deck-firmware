#include "led.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

static struct qcc74x_device_s *gpio;
static SemaphoreHandle_t led_ap_mutex;
static SemaphoreHandle_t led_sys_mutex;
static SemaphoreHandle_t led_srv_mutex;

typedef enum {
    LED_STATE_NONE,
    LED_STATE_BLINK
} led_state_t;

static led_state_t led_ap_state = LED_STATE_NONE;
static led_state_t led_sys_state = LED_STATE_NONE;
static led_state_t led_srv_state = LED_STATE_NONE;

static void set_led_state(uint8_t pin, bool on, SemaphoreHandle_t mutex)
{
    xSemaphoreTake(mutex, portMAX_DELAY);
    if (on) {
        qcc74x_gpio_set(gpio, pin);
    } else {
        qcc74x_gpio_reset(gpio, pin);
    }
    xSemaphoreGive(mutex);
}

static void led_task(void *pvParameters)
{
    while (1) {
        if (led_ap_state == LED_STATE_BLINK) {
            qcc74x_gpio_set(gpio, LED_AP);
            vTaskDelay(pdMS_TO_TICKS(500));
            qcc74x_gpio_reset(gpio, LED_AP);
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        if (led_sys_state == LED_STATE_BLINK) {
            qcc74x_gpio_set(gpio, LED_SYS);
            vTaskDelay(pdMS_TO_TICKS(500));
            qcc74x_gpio_reset(gpio, LED_SYS);
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        if (led_srv_state == LED_STATE_BLINK) {
            qcc74x_gpio_set(gpio, LED_SRV);
            vTaskDelay(pdMS_TO_TICKS(500));
            qcc74x_gpio_reset(gpio, LED_SRV);
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void led_init()
{
    gpio = qcc74x_device_get_by_name("gpio");
    qcc74x_gpio_init(gpio, LED_AP, GPIO_OUTPUT | GPIO_PULLDOWN | GPIO_SMT_EN | GPIO_DRV_0);
    qcc74x_gpio_init(gpio, LED_SYS, GPIO_OUTPUT | GPIO_PULLDOWN | GPIO_SMT_EN | GPIO_DRV_0);
    qcc74x_gpio_init(gpio, LED_SRV, GPIO_OUTPUT | GPIO_PULLDOWN | GPIO_SMT_EN | GPIO_DRV_0);
    
    led_ap_mutex = xSemaphoreCreateMutex();
    led_sys_mutex = xSemaphoreCreateMutex();
    led_srv_mutex = xSemaphoreCreateMutex();
}

void led_start(void)
{
    xTaskCreate(led_task, "led_task", configMINIMAL_STACK_SIZE, NULL, TASK_PRIORITY_LED, NULL);
}

void led_set_ap(bool on)
{
    if (led_ap_state == LED_STATE_NONE) {
        set_led_state(LED_AP, on, led_ap_mutex);
    }
}

void led_set_sys(bool on)
{
    if (led_sys_state == LED_STATE_NONE) {
        set_led_state(LED_SYS, on, led_sys_mutex);
    }
}

void led_set_srv(bool on)
{
    if (led_srv_state == LED_STATE_NONE) {
        set_led_state(LED_SRV, on, led_srv_mutex);
    }
}

void led_set_ap_blink(bool enable)
{
    led_ap_state = enable ? LED_STATE_BLINK : LED_STATE_NONE;
}

void led_set_sys_blink(bool enable)
{
    led_sys_state = enable ? LED_STATE_BLINK : LED_STATE_NONE;
}

void led_set_srv_blink(bool enable)
{
    led_srv_state = enable ? LED_STATE_BLINK : LED_STATE_NONE;
}

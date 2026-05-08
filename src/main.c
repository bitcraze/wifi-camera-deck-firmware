#include "board.h"
#include "camera.h"
#include "wifi.h"
#include "udp_server.h"
#include "FreeRTOS.h"
#include "task.h"
#include "led.h"

#ifdef CONFIG_DISABLE_CONSOLE
#define printf(...) ((void)0)
#endif

int main(void)
{
    board_init();
    board_dvp_gpio_init();
    led_init();

    printf("\r\nStarting MJPEG Camera Stream with FreeRTOS and WiFi...\r\n");

    camera_init();
    wifi_init();

    camera_start_task();
    udp_server_start_task();

    led_set_ap_blink(true);

    /* Start FreeRTOS scheduler - this enables interrupts properly */
    vTaskStartScheduler();

    /* Should never reach here */
    while (1) {
    }
}

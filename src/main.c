#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#include "camera.h"
#include "consoleservice.h"
#include "apiservice.h"
#include "led.h"
#include "mdnsresponder.h"
#include "mjpegstreamer.h"
#include "uartruntime.h"
#include "wifi.h"

int main(void)
{
    consoleservice_init();

    /* Initialize board */
    board_init();
    if (!consoleservice_promote_spool_to_psram()) {
        CONSOLE_WARN(SYS, "Console history limited to 4 KB, PSRAM allocation failed");
    }
    board_dvp_gpio_init();

    /* Initialize modules */
    led_init();

    camera_init();
    wifi_init();
    mjpegstreamer_init();
    apiservice_init();
    mdnsresponder_init();

    /* Start modules */
    led_start();
    wifi_start();
    camera_start();
    mjpegstreamer_start();
    apiservice_start();
    mdnsresponder_start();

#ifdef CONFIG_ENABLE_UART_RUNTIME
    if (uartruntime_init() != 0) {
        CONSOLE_ERROR(UART, "Invalid link configuration, stopped");
        while (1) {
        }
    }
    /* The runtime receives the API Service responses. Set before
     * uartruntime_start(), so before the first API Service request. */
    apiservice_set_response_handler(uartruntime_submit_apiservice_response);
    apiservice_set_notify_handler(uartruntime_submit_apiservice_notify);
    uartruntime_start();
#else
    CONSOLE_WARN(UART, "Link to the Crazyflie disabled in this build");
#endif

    /* Start FreeRTOS scheduler - this enables interrupts properly */
    vTaskStartScheduler();

    /* Should never reach here */
    while (1) {
    }
}

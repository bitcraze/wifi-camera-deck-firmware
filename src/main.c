#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#include "camera.h"
#include "consoleservice.h"
#include "controlservice.h"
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
        printf("[CONSOLE] PSRAM allocation failed; using 4 KiB console buffer\r\n");
    }
    board_dvp_gpio_init();

    /* Initialize modules */
    printf("\r\nInitializing all modules...\r\n");
    led_init();
    printf("\r\n[CONSOLE] Stdout capture active; optional UART2 copy TX on GPIO%u via QCC %s at 2000000 baud\r\n",
           (unsigned int)CAMERA_DECK_CONNECTOR_UART2_TX_PIN,
           CAMERA_DECK_CONNECTOR_UART2_DEVICE_NAME);
    printf("\r\nStarting MJPEG Camera Stream with FreeRTOS and WiFi...\r\n");

    camera_init();
    wifi_init();
    mjpegstreamer_init();
    controlservice_init();
    mdnsresponder_init();

    /* Start modules */
    printf("\r\nStarting all modules...\r\n");
    led_start();
    wifi_start();
    camera_start();
    mjpegstreamer_start();
    controlservice_start();
    mdnsresponder_start();

#ifdef CONFIG_ENABLE_UART_RUNTIME
    if (uartruntime_init() != 0) {
        printf("[UART] Invalid static UART Link configuration; stopping\r\n");
        while (1) {
        }
    }
    /* The runtime receives the Control Service responses. Set before
     * uartruntime_start(), so before the first Control request. */
    controlservice_set_response_handler(uartruntime_submit_control_response);
    controlservice_set_notify_handler(uartruntime_submit_control_notify);
    uartruntime_start();
#else
    printf("[UART] Camera Deck Control Link runtime disabled on connector UART1\r\n");
#endif

    /* Start FreeRTOS scheduler - this enables interrupts properly */
    vTaskStartScheduler();

    /* Should never reach here */
    while (1) {
    }
}

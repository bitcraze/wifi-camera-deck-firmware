#include "board.h"
#include "camera.h"
#include "wifi.h"
#include "mjpegstreamer.h"
#include "FreeRTOS.h"
#include "task.h"
#include "led.h"

#ifdef CONFIG_DISABLE_CONSOLE
#define printf(...) ((void)0)
#endif

int main(void)
{
    /* Initialize board */
    board_init();
    board_dvp_gpio_init();

    /* Initialize modules */
    printf("\r\nInitializing all modules...\r\n");
    led_init();
    printf("\r\n[CONSOLE] Connector UART2 TX on GPIO%u via QCC %s at 2000000 baud\r\n",
           (unsigned int)CAMERA_DECK_CONNECTOR_UART2_TX_PIN,
           CAMERA_DECK_CONNECTOR_UART2_DEVICE_NAME);
    printf("\r\nStarting MJPEG Camera Stream with FreeRTOS and WiFi...\r\n");

    camera_init();
    wifi_init();
    mjpegstreamer_init();

    /* Start modules */
    printf("\r\nStarting all modules...\r\n");
    led_start();
    wifi_start();
    camera_start();
    mjpegstreamer_start();

    /* Start FreeRTOS scheduler - this enables interrupts properly */
    vTaskStartScheduler();

    /* Should never reach here */
    while (1) {
    }
}

#include <stdbool.h>

#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#include "camera.h"
#include "consoleservice.h"
#include "apiservice.h"
#include "led.h"
#include "mdnsresponder.h"
#include "mjpegstreamer.h"
#include "network.h"
#include "uartruntime.h"
#include "wifi.h"

/* Reports a failed init on the console. Returns whether the init succeeded. */
static bool check_init(int32_t result, const char *module)
{
    if (result != 0) {
        CONSOLE_ERROR(SYS, "%s init failed", module);
        return false;
    }
    return true;
}

int main(void)
{
    bool init_ok = true;

    consoleservice_init();

    /* Initialize board */
    board_init();
    if (!consoleservice_promote_spool_to_psram()) {
        CONSOLE_WARN(SYS, "Console history limited to 4 KB, PSRAM allocation failed");
    }
    board_dvp_gpio_init();

    /* Initialize modules, in dependency order. A failed init does not stop
     * the startup, so that the failure can be shown on the LEDs. */
    init_ok &= check_init(led_init(), "LED");
    init_ok &= check_init(camera_init(), "Camera");
    init_ok &= check_init(network_init(), "Network");
    init_ok &= check_init(wifi_init(), "WiFi");
    init_ok &= check_init(mjpegstreamer_init(), "MJPEG streamer");
    init_ok &= check_init(apiservice_init(), "API Service");
    init_ok &= check_init(mdnsresponder_init(), "mDNS responder");

#ifdef CONFIG_ENABLE_UART_RUNTIME
    /* The runtime receives the API Service responses. Set before
     * uartruntime_init(), so before the first API Service request. */
    apiservice_set_response_handler(uartruntime_submit_apiservice_response);
    apiservice_set_notify_handler(uartruntime_submit_apiservice_notify);
    init_ok &= check_init(uartruntime_init(), "UART runtime");
#else
    CONSOLE_WARN(UART, "Link to the Crazyflie disabled in this build");
#endif

    if (!init_ok) {
        CONSOLE_ERROR(SYS, "System init failed");
    }
    led_set_system_init_result(init_ok);

    /* Start FreeRTOS scheduler - this enables interrupts properly */
    vTaskStartScheduler();

    /* Should never reach here */
    while (1) {
    }
}

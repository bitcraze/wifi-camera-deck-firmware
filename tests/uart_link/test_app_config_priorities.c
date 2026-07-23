#include "app_config.h"

_Static_assert(TASK_PRIORITY_UART_TX > TASK_PRIORITY_CAMERA,
               "UART TX priority must be higher than camera priority");
_Static_assert(TASK_PRIORITY_UART_TX > TASK_PRIORITY_MJPEGSTREAMER,
               "UART TX priority must be higher than MJPEG streamer priority");
_Static_assert(TASK_PRIORITY_UART_TX > TASK_PRIORITY_WIFI,
               "UART TX priority must be higher than WiFi priority");
_Static_assert(TASK_PRIORITY_UART_RX > TASK_PRIORITY_UART_TX,
               "UART RX priority must be higher than UART TX priority");

int main(void)
{
    return 0;
}

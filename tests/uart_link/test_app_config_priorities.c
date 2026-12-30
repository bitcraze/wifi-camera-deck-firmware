#include "app_config.h"

_Static_assert(TASK_PRIORITY_UART_CONSOLE < TASK_PRIORITY_UART_TX,
               "Console wakeup task must allow UART TX and RX to preempt it");
_Static_assert(TASK_PRIORITY_UART_TX > TASK_PRIORITY_CAMERA,
               "UART TX priority must be higher than camera priority");
_Static_assert(TASK_PRIORITY_UART_TX > TASK_PRIORITY_MJPEGSTREAMER,
               "UART TX priority must be higher than MJPEG streamer priority");
/* The one exception, PACKET_BURST_MAX in mjpegstreamer.c keeps it short. */
_Static_assert(TASK_PRIORITY_MJPEGSTREAMER_SENDING > TASK_PRIORITY_UART_RX,
               "MJPEG streamer priority while sending is above the UART tasks");
_Static_assert(TASK_PRIORITY_UART_TX > TASK_PRIORITY_WIFI,
               "UART TX priority must be higher than WiFi priority");
_Static_assert(TASK_PRIORITY_APISERVICE < TASK_PRIORITY_UART_CONSOLE,
               "API Service task must allow the UART tasks to preempt it");
_Static_assert(TASK_PRIORITY_APISERVICE > TASK_PRIORITY_WIFI,
               "API Service task priority must be higher than WiFi priority");
_Static_assert(TASK_PRIORITY_UART_RX > TASK_PRIORITY_UART_TX,
               "UART RX priority must be higher than UART TX priority");

int main(void)
{
    return 0;
}

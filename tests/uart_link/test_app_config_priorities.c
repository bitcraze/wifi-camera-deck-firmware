#include "app_config.h"

_Static_assert(TASK_PRIORITY_UART > TASK_PRIORITY_CAMERA,
               "UART runtime priority must be higher than camera priority");
_Static_assert(TASK_PRIORITY_UART > TASK_PRIORITY_MJPEGSTREAMER,
               "UART runtime priority must be higher than MJPEG streamer priority");
_Static_assert(TASK_PRIORITY_UART > TASK_PRIORITY_WIFI,
               "UART runtime priority must be higher than WiFi priority");

int main(void)
{
    return 0;
}

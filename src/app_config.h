#pragma once

/*------------
Task priorities
-------------*/

/* FreeRTOS required defines */
#define configMAX_PRIORITIES      32 // TODO: Used to statically allocate memory. Evaluate what value is needed.
#define configTIMER_TASK_PRIORITY (configMAX_PRIORITIES - 1)

/* Task priorities. Higher value = higher priority. */
typedef enum {
    TASK_PRIORITY_IDLE_RESERVED = 0,                          /* reserved for FreeRTOS idle task - do not use */
    TASK_PRIORITY_LED,
    TASK_PRIORITY_CAMERA,
    TASK_PRIORITY_MJPEGSTREAMER,
    /* Above the stream so lookups are answered under load, it does little work */
    TASK_PRIORITY_MDNSRESPONDER,
    /* Handles the WiFi events: rare and short, so below the SDK's WiFi task */
    TASK_PRIORITY_WIFI_EVENT,
    TASK_PRIORITY_WIFI,
    TASK_PRIORITY_APISERVICE,
    /*
     * UART is the required control/liveness path. Keep it above camera, MJPEG,
     * and WiFi throughput work so the RX ring is drained under streaming load.
     * Exception: TASK_PRIORITY_MJPEGSTREAMER_SENDING, for a few packets at a time.
     */
    TASK_PRIORITY_UART_CONSOLE,
    TASK_PRIORITY_UART_TX,
    TASK_PRIORITY_UART_RX,
    
    /* High priority tasks */
    /* The stream while it sends a frame: above the SDK's WiFi task (27), which otherwise interrupts it
     * for each packet. PACKET_BURST_MAX limits how long the tasks below it wait. */
    TASK_PRIORITY_MJPEGSTREAMER_SENDING = 28,
    TASK_PRIORITY_TIMER_RESERVED = configTIMER_TASK_PRIORITY, /* reserved for FreeRTOS timer task */
    TASK_PRIORITY_MAX_PRIORITIES = configMAX_PRIORITIES,      /* priorities must be below this */
} task_priority_t;

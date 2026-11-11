#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "controlservice.h"

/* Working FreeRTOS fakes for the control task, and a response handler that
 * saves the response. Used by the Control Service host tests, which link
 * controlservice.c. */

typedef struct controlservice_task_fake_t {
    /* Saved by xTaskCreate(). */
    void (*entry)(void *);
    UBaseType_t priority;
    uint32_t tasks_created;
    /* Pending notifications of the control task. */
    uint32_t notifications;
    /* Saved by controlservice_task_fake_response_handler(). */
    uint32_t response_calls;
    uint8_t response[CONTROLSERVICE_MAX_MESSAGE_BYTES];
    size_t response_len;
} controlservice_task_fake_t;

extern controlservice_task_fake_t g_controlservice_task_fake;

/* A controlservice_response_handler_t that saves the response. */
void controlservice_task_fake_response_handler(const uint8_t *response,
                                               size_t response_len);

/* Run the control task until it waits for the next notification. */
void controlservice_task_fake_run_until_blocked(void);

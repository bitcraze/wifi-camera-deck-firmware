#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "apiservice.h"

/* Working FreeRTOS fakes for the API Service task, and a response handler that
 * saves the response. Used by the API Service host tests, which link
 * apiservice.c. */

typedef struct apiservice_task_fake_t {
    /* Saved by xTaskCreate(). */
    void (*entry)(void *);
    UBaseType_t priority;
    uint32_t tasks_created;
    /* Pending notifications of the API Service task. */
    uint32_t notifications;
    /* Saved by apiservice_task_fake_response_handler(). */
    uint32_t response_calls;
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];
    size_t response_len;
    /* Saved by apiservice_task_fake_notify_handler(), which refuses the
     * message while notify_busy is set. */
    bool notify_busy;
    uint32_t notify_calls;
    uint32_t notify_taken;
    uint8_t notify[APISERVICE_MAX_MESSAGE_BYTES];
    size_t notify_len;
    /* 'R' for each response and 'N' for each NOTIFY taken, in order. */
    char order[16];
    size_t order_len;
} apiservice_task_fake_t;

extern apiservice_task_fake_t g_apiservice_task_fake;

/* A apiservice_response_handler_t that saves the response. */
void apiservice_task_fake_response_handler(const uint8_t *response,
                                               size_t response_len);

/* A apiservice_notify_handler_t that saves the message it takes. */
bool apiservice_task_fake_notify_handler(const uint8_t *message,
                                             size_t message_len);

/* Run the API Service task until it waits for the next notification. */
void apiservice_task_fake_run_until_blocked(void);

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "controlservice.h"

/* Mock of the Control Service for the tests of the UART runtime. It provides
 * controlservice_submit_request(), records the requests it receives, and
 * accepts or refuses them as the test sets it up. The test decides when the
 * response arrives and what it contains. */

typedef struct controlservice_mock_t {
    /* Set by the test. */
    bool refuse;
    /* Recorded by the mock. */
    uint32_t submit_calls;
    uint8_t request[CONTROLSERVICE_MAX_MESSAGE_BYTES];
    size_t request_len;
    size_t response_capacity;
    uint32_t notify_ready_calls;
} controlservice_mock_t;

extern controlservice_mock_t g_controlservice_mock;

void controlservice_mock_reset(void);

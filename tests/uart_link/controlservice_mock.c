#include "controlservice_mock.h"

#include <string.h>

#include "test_support.h"

controlservice_mock_t g_controlservice_mock;

void controlservice_mock_reset(void)
{
    memset(&g_controlservice_mock, 0, sizeof(g_controlservice_mock));
}

void controlservice_notify_handler_ready(void)
{
    g_controlservice_mock.notify_ready_calls++;
}

bool controlservice_submit_request(const uint8_t *request,
                                   size_t request_len,
                                   size_t response_capacity)
{
    g_controlservice_mock.submit_calls++;
    if (g_controlservice_mock.refuse) {
        return false;
    }

    TEST_ASSERT_TRUE(request != NULL);
    TEST_ASSERT_TRUE(request_len <= sizeof(g_controlservice_mock.request));
    /* The payload is only borrowed: copy it, as the Control Service does. */
    memcpy(g_controlservice_mock.request, request, request_len);
    g_controlservice_mock.request_len = request_len;
    g_controlservice_mock.response_capacity = response_capacity;
    return true;
}

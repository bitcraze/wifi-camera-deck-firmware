#include "apiservice_mock.h"

#include <string.h>

#include "test_support.h"

apiservice_mock_t g_apiservice_mock;

void apiservice_mock_reset(void)
{
    memset(&g_apiservice_mock, 0, sizeof(g_apiservice_mock));
}

void apiservice_notify_handler_ready(void)
{
    g_apiservice_mock.notify_ready_calls++;
}

bool apiservice_submit_request(const uint8_t *request,
                                   size_t request_len,
                                   size_t response_capacity)
{
    g_apiservice_mock.submit_calls++;
    if (g_apiservice_mock.refuse) {
        return false;
    }

    TEST_ASSERT_TRUE(request != NULL);
    TEST_ASSERT_TRUE(request_len <= sizeof(g_apiservice_mock.request));
    /* The payload is only borrowed: copy it, as the API Service does. */
    memcpy(g_apiservice_mock.request, request, request_len);
    g_apiservice_mock.request_len = request_len;
    g_apiservice_mock.response_capacity = response_capacity;
    return true;
}

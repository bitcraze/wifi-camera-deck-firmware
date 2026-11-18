#include "controlservice_task_fake.h"

#include <setjmp.h>
#include <string.h>

#include "task.h"
#include "test_support.h"

controlservice_task_fake_t g_controlservice_task_fake;

/* The task loop never returns. ulTaskNotifyTake() jumps back here when the
 * task would block, the same way as in test_uartruntime_wakeup.c. */
static jmp_buf s_task_blocked;

BaseType_t xTaskCreate(void (*entry)(void *), const char *name,
                       uint16_t stack, void *context, UBaseType_t priority,
                       TaskHandle_t *handle)
{
    (void)name;
    (void)stack;
    (void)context;
    g_controlservice_task_fake.entry = entry;
    g_controlservice_task_fake.priority = priority;
    g_controlservice_task_fake.tasks_created++;
    *handle = &g_controlservice_task_fake;
    return pdPASS;
}

void xTaskNotifyGive(TaskHandle_t task)
{
    TEST_ASSERT_TRUE(task == &g_controlservice_task_fake);
    g_controlservice_task_fake.notifications++;
}

uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait)
{
    TEST_ASSERT_EQ_INT(pdTRUE, clear);
    TEST_ASSERT_EQ_INT(portMAX_DELAY, wait);
    if (g_controlservice_task_fake.notifications == 0u) {
        longjmp(s_task_blocked, 1);
    }
    const uint32_t count = g_controlservice_task_fake.notifications;
    g_controlservice_task_fake.notifications = 0u;
    return count;
}

void controlservice_task_fake_response_handler(const uint8_t *response,
                                               size_t response_len)
{
    TEST_ASSERT_TRUE(response_len <= sizeof(g_controlservice_task_fake.response));
    TEST_ASSERT_TRUE(response_len == 0u || response != NULL);
    g_controlservice_task_fake.response_calls++;
    if (response_len > 0u) {
        memcpy(g_controlservice_task_fake.response, response, response_len);
    }
    g_controlservice_task_fake.response_len = response_len;
    if (g_controlservice_task_fake.order_len <
        sizeof(g_controlservice_task_fake.order)) {
        g_controlservice_task_fake.order[g_controlservice_task_fake.order_len++] = 'R';
    }
}

bool controlservice_task_fake_notify_handler(const uint8_t *message,
                                             size_t message_len)
{
    TEST_ASSERT_TRUE(message != NULL);
    TEST_ASSERT_TRUE(message_len <= sizeof(g_controlservice_task_fake.notify));
    g_controlservice_task_fake.notify_calls++;
    if (g_controlservice_task_fake.notify_busy) {
        return false;
    }
    g_controlservice_task_fake.notify_taken++;
    memcpy(g_controlservice_task_fake.notify, message, message_len);
    g_controlservice_task_fake.notify_len = message_len;
    if (g_controlservice_task_fake.order_len <
        sizeof(g_controlservice_task_fake.order)) {
        g_controlservice_task_fake.order[g_controlservice_task_fake.order_len++] = 'N';
    }
    return true;
}

void controlservice_task_fake_run_until_blocked(void)
{
    TEST_ASSERT_TRUE(g_controlservice_task_fake.entry != NULL);
    if (setjmp(s_task_blocked) == 0) {
        g_controlservice_task_fake.entry(NULL);
        TEST_ASSERT_TRUE(false);
    }
}

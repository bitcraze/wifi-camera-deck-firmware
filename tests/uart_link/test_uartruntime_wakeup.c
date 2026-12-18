#include "test_support.h"
#include "consoleservice.h"
#include "apiservice_mock.h"
#include "board.h"
#include "uartruntime.h"
#include "uarttransport.h"
#include "uartlink_initiator_fixture.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include <setjmp.h>
#include <string.h>

static uarttransport_config_t s_transport;
static uartlink_initiator_fixture_t s_peer;
static void (*s_task_entry)(void *);
static uint32_t s_notifications;
static uint32_t s_task_notifications;
static uint32_t s_isr_notifications;
static bool s_inside_isr;
static bool s_transport_initialized;
static bool s_transport_busy;
static jmp_buf s_task_blocked;

BaseType_t xPortIsInsideInterrupt(void)
{
    return s_inside_isr;
}

void board_control_uart_gpio_init(void)
{
}

const board_control_uart_t *board_control_uart(void)
{
    static const board_control_uart_t uart = {
        .device_name = "fake-uart",
        .tx_pin = 1u,
        .rx_pin = 0u,
    };
    return &uart;
}

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    storage->taken = false;
    return storage;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t wait)
{
    (void)wait;
    if (semaphore->taken) {
        return pdFALSE;
    }
    semaphore->taken = true;
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    TEST_ASSERT_TRUE(semaphore->taken);
    semaphore->taken = false;
    return pdTRUE;
}

BaseType_t xTaskCreate(void (*entry)(void *), const char *name,
                       uint16_t stack, void *context, UBaseType_t priority,
                       TaskHandle_t *handle)
{
    (void)name;
    (void)stack;
    (void)context;
    (void)priority;
    TEST_ASSERT_TRUE(s_transport_initialized);
    s_task_entry = entry;
    *handle = &s_notifications;
    return pdPASS;
}

void xTaskNotifyGive(TaskHandle_t task)
{
    TEST_ASSERT_TRUE(!s_inside_isr);
    TEST_ASSERT_TRUE(task == &s_notifications);
    s_task_notifications++;
    s_notifications++;
}

void vTaskNotifyGiveFromISR(TaskHandle_t task, BaseType_t *woken)
{
    TEST_ASSERT_TRUE(s_inside_isr);
    TEST_ASSERT_TRUE(task == &s_notifications);
    s_isr_notifications++;
    s_notifications++;
    *woken = pdFALSE;
}

uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait)
{
    TEST_ASSERT_EQ_INT(pdTRUE, clear);
    TEST_ASSERT_EQ_INT(portMAX_DELAY, wait);
    if (s_notifications == 0u) {
        longjmp(s_task_blocked, 1);
    }
    const uint32_t count = s_notifications;
    s_notifications = 0u;
    return count;
}

int32_t uarttransport_init(const uarttransport_config_t *config)
{
    s_transport = *config;
    s_transport_initialized = true;
    return 0;
}

bool uarttransport_send_try(const uint8_t *packet, uint16_t length)
{
    if (s_transport_busy) {
        return false;
    }
    for (uint16_t i = 0u; i < length; i++) {
        TEST_ASSERT_EQ_INT(UARTLINK_OK,
            uartlink_initiator_fixture_receive_byte(&s_peer, packet[i]));
    }
    return true;
}

void uarttransport_send_tx_slot(uarttransport_tx_slot_t *slot,
                                const uint8_t *packet, uint16_t length)
{
    slot->reserved = false;
    (void)uarttransport_send_try(packet, length);
}

void uarttransport_wait_tx_slot(uarttransport_tx_slot_t *slot)
{
    slot->reserved = true;
}

void uarttransport_release_tx_slot(uarttransport_tx_slot_t *slot)
{
    slot->reserved = false;
}

static void run_console_until_blocked(void)
{
    if (setjmp(s_task_blocked) == 0) {
        s_task_entry(NULL);
        TEST_ASSERT_TRUE(false);
    }
}

static void receive_frame(const uint8_t *frame, size_t length)
{
    s_transport.receive(s_transport.context, frame, (uint16_t)length);
}

static void expect_console(uint8_t console, const char *expected)
{
    uint8_t service;
    uint8_t payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t length;
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_take_rx(
        &s_peer, &service, payload, sizeof(payload), &length));
    TEST_ASSERT_EQ_INT(console, service);
    TEST_ASSERT_EQ_INT(strlen(expected), length);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)expected, payload, length);
}

/* The runtime reports the established link as a console line. */
#define BOOT_OUTPUT "boot[   0.000] UART   Connected to the Crazyflie\r\n"

int main(void)
{
    consoleservice_init();
    qcc74x_console_write((const uint8_t *)"boot", 4u);
    TEST_ASSERT_EQ_INT(0u, s_task_notifications);
    TEST_ASSERT_EQ_INT(0u, s_isr_notifications);
    uartlink_initiator_fixture_init(&s_peer);
    TEST_ASSERT_EQ_INT(0, uartruntime_init());
    /* A deck that restarts tells the Crazyflie, which connects again. */
    TEST_ASSERT_EQ_INT(1u, s_peer.boot_notices);
    TEST_ASSERT_EQ_INT(1u, s_task_notifications);
    run_console_until_blocked();
    TEST_ASSERT_EQ_INT(4u,
        consoleservice_get_spool_pending_size(consoleservice_get_spool()));

    uint8_t frame[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t length;
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_establish(
        &s_peer, frame, sizeof(frame), &length));
    receive_frame(frame, length);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_get_service_count(
        &s_peer, frame, sizeof(frame), &length));
    receive_frame(frame, length);
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_get_service_descriptor(
        &s_peer, 1u, frame, sizeof(frame), &length));
    receive_frame(frame, length);
    const uint8_t console = s_peer.descriptors[1].handle;
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(&s_peer, console));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_credit_update(
        &s_peer, console, 1u, frame, sizeof(frame), &length));
    receive_frame(frame, length);
    expect_console(console, BOOT_OUTPUT);

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_credit_update(
        &s_peer, console, 1u, frame, sizeof(frame), &length));
    receive_frame(frame, length);
    const uint32_t task_notifications = s_task_notifications;
    qcc74x_console_write((const uint8_t *)"task", 4u);
    TEST_ASSERT_EQ_INT(task_notifications + 1u, s_task_notifications);
    /* No RX or transport callback: new output alone must wake and drain. */
    run_console_until_blocked();
    expect_console(console, "task");

    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_credit_update(
        &s_peer, console, 1u, frame, sizeof(frame), &length));
    receive_frame(frame, length);
    s_inside_isr = true;
    qcc74x_console_write((const uint8_t *)"isr", 3u);
    s_inside_isr = false;
    TEST_ASSERT_EQ_INT(1u, s_isr_notifications);
    run_console_until_blocked();
    expect_console(console, "isr");
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_credit_update(
        &s_peer, console, 1u, frame, sizeof(frame), &length));
    receive_frame(frame, length);
    s_transport_busy = true;
    qcc74x_console_write((const uint8_t *)"busy", 4u);
    run_console_until_blocked();
    TEST_ASSERT_EQ_INT(4u,
        consoleservice_get_spool_pending_size(consoleservice_get_spool()));
    s_transport_busy = false;
    s_transport.transmit_ready(s_transport.context);
    expect_console(console, "busy");
    TEST_ASSERT_EQ_INT(0u,
        consoleservice_get_spool_pending_size(consoleservice_get_spool()));

    /* An API Service request goes to the API Service. The response that the
     * API Service task submits wakes the runtime task, which sends it. */
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_get_service_descriptor(
        &s_peer, 0u, frame, sizeof(frame), &length));
    receive_frame(frame, length);
    const uint8_t apiservice = s_peer.descriptors[0].handle;
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_bind_service(&s_peer, apiservice));
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_credit_update(
        &s_peer, apiservice, 1u, frame, sizeof(frame), &length));
    receive_frame(frame, length);
    const uint8_t request[] = { 0x01u, 0x07u, 0x01u, 'a' };
    TEST_ASSERT_EQ_INT(UARTLINK_OK, uartlink_initiator_fixture_make_normal_frame(
        &s_peer, apiservice, request, sizeof(request), frame, sizeof(frame), &length));
    receive_frame(frame, length);
    TEST_ASSERT_EQ_INT(1u, g_apiservice_mock.submit_calls);
    TEST_ASSERT_BYTES_EQ(request, g_apiservice_mock.request, sizeof(request));

    const uint32_t notifications_before = s_task_notifications;
    const uint8_t response[] = { 0x80u, 0x07u };
    uartruntime_submit_apiservice_response(response, sizeof(response));
    TEST_ASSERT_EQ_INT(notifications_before + 1u, s_task_notifications);
    run_console_until_blocked();
    uint8_t service;
    uint8_t payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t payload_len;
    TEST_ASSERT_TRUE(uartlink_initiator_fixture_take_rx(
        &s_peer, &service, payload, sizeof(payload), &payload_len));
    TEST_ASSERT_EQ_INT(apiservice, service);
    TEST_ASSERT_EQ_INT(sizeof(response), payload_len);
    TEST_ASSERT_BYTES_EQ(response, payload, payload_len);
    TEST_ASSERT_EQ_INT(1u, uartlink_initiator_fixture_get_tx_credit(&s_peer, apiservice));
    return 0;
}

#include "uartruntime.h"

#include <stdint.h>
#include <stdio.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "app_config.h"
#include "board.h"
#include "consoleservice.h"
#include "uartlink.h"
#include "uartruntime_core.h"
#include "uarttransport.h"

#define UART_BAUDRATE 1000000u
#define UART_CONSOLE_TASK_STACK_WORDS 1024u

static uartruntime_core_t s_runtime_core;
static uartlink_link_state_t s_last_state;
static StaticSemaphore_t s_runtime_mutex_storage;
static SemaphoreHandle_t s_runtime_mutex;
static StaticSemaphore_t s_blocking_tx_mutex_storage;
static SemaphoreHandle_t s_blocking_tx_mutex;
static volatile bool s_rx_fault_pending;
static volatile bool s_tx_ready_pending;
static uarttransport_tx_slot_t *s_reserved_tx_slot;
/* Sends the console output and the pending API Service response. */
static TaskHandle_t s_console_task;

_Static_assert(UARTTRANSPORT_MAX_PACKET_BYTES >=
                   (UARTRUNTIME_MAX_PAYLOAD_BYTES + UARTLINK_FRAME_OVERHEAD),
               "UART transport packet capacity must fit the profile MTU");
_Static_assert(UARTTRANSPORT_TX_QUEUE_SLOTS >=
                   (UARTLINK_LINK_MANAGEMENT_RESERVE + 2u),
               "TX queue must preserve Link progress during one reservation");

_Noreturn static void runtime_halt(const char *message)
{
    CONSOLE_ERROR(UART, "Internal error, stopped: %s", message);
    while (1) {}
}

static bool runtime_write_packet_try(void *context,
                                     const uint8_t *packet,
                                     uint16_t length)
{
    (void)context;
    if (s_reserved_tx_slot != NULL) {
        uarttransport_send_tx_slot(s_reserved_tx_slot, packet, length);
        s_reserved_tx_slot = NULL;
        return true;
    }
    return uarttransport_send_try(packet, length);
}

static void runtime_report_state_change(void)
{
    const uartlink_link_state_t state =
        uartruntime_core_get_state(&s_runtime_core);
    if (state != s_last_state) {
        switch (state) {
        case UARTLINK_LINK_ACTIVE:
            CONSOLE_INFO(UART, "Connected to the Crazyflie");
            break;
        case UARTLINK_LINK_FAULT:
            CONSOLE_WARN(UART, "Link to the Crazyflie failed");
            break;
        default:
            CONSOLE_INFO(UART, "Not connected to the Crazyflie");
            break;
        }
        s_last_state = state;
    }
}

static void runtime_lock_wait(void)
{
    if (xSemaphoreTake(s_runtime_mutex, portMAX_DELAY) != pdTRUE) {
        runtime_halt("Failed to take runtime mutex!");
    }
}

static void runtime_unlock(void)
{
    if (xSemaphoreGive(s_runtime_mutex) != pdTRUE) {
        runtime_halt("Failed to release runtime mutex!");
    }
}

static void runtime_lock_blocking_tx(void)
{
    if (xSemaphoreTake(s_blocking_tx_mutex, portMAX_DELAY) != pdTRUE) {
        runtime_halt("Failed to serialize blocking TX admission!");
    }
}

static void runtime_unlock_blocking_tx(void)
{
    if (xSemaphoreGive(s_blocking_tx_mutex) != pdTRUE) {
        runtime_halt("Failed to release blocking TX admission!");
    }
}

static void runtime_drain_pending_events_locked(void)
{
    while (1) {
        taskENTER_CRITICAL();
        const bool rx_fault_pending = s_rx_fault_pending;
        const bool tx_ready_pending = s_tx_ready_pending;
        s_rx_fault_pending = false;
        s_tx_ready_pending = false;
        taskEXIT_CRITICAL();

        if (!rx_fault_pending && !tx_ready_pending) {
            return;
        }
        if (rx_fault_pending) {
            uartruntime_core_note_rx_overflow(&s_runtime_core);
        }
        if (tx_ready_pending) {
            uartruntime_core_process(&s_runtime_core);
        }
    }
}

static void runtime_try_drain_pending_events(void)
{
    while (s_runtime_mutex != NULL &&
           xSemaphoreTake(s_runtime_mutex, 0u) == pdTRUE) {
        runtime_drain_pending_events_locked();
        runtime_report_state_change();
        runtime_unlock();

        taskENTER_CRITICAL();
        const bool pending = s_rx_fault_pending || s_tx_ready_pending;
        taskEXIT_CRITICAL();
        if (!pending) {
            return;
        }
    }
}

static void runtime_transmit_ready(void *context)
{
    (void)context;
    taskENTER_CRITICAL();
    s_tx_ready_pending = true;
    taskEXIT_CRITICAL();
    runtime_try_drain_pending_events();
}

static uartruntime_tx_result_t runtime_map_core_tx_result(
    uartruntime_core_tx_result_t result,
    bool blocking)
{
    if (result == UARTRUNTIME_CORE_TX_ACCEPTED) {
        return UARTRUNTIME_TX_ACCEPTED;
    }
    if (result == UARTRUNTIME_CORE_TX_NO_CREDIT) {
        return UARTRUNTIME_TX_NO_CREDIT;
    }
    if (!blocking && result == UARTRUNTIME_CORE_TX_BUSY) {
        return UARTRUNTIME_TX_BUSY;
    }

    runtime_halt("TX invariant failure!");
}

static void runtime_receive(void *context,
                            const uint8_t *bytes,
                            uint16_t length)
{
    (void)context;
    runtime_lock_wait();
    runtime_drain_pending_events_locked();
    uartruntime_core_receive(&s_runtime_core, bytes, length);
    runtime_drain_pending_events_locked();
    runtime_report_state_change();
    runtime_unlock();
    runtime_try_drain_pending_events();
}

static void runtime_receive_fault(void *context,
                                  uarttransport_rx_fault_t fault)
{
    (void)context;
    (void)fault;

    taskENTER_CRITICAL();
    s_rx_fault_pending = true;
    taskEXIT_CRITICAL();
    runtime_try_drain_pending_events();
}

static void runtime_console_output_ready(void *context)
{
    TaskHandle_t task = context;
    if (xPortIsInsideInterrupt()) {
        BaseType_t higher_priority_woken = pdFALSE;
        vTaskNotifyGiveFromISR(task, &higher_priority_woken);
        portYIELD_FROM_ISR(higher_priority_woken);
    } else {
        xTaskNotifyGive(task);
    }
}

static void runtime_console_task(void *context)
{
    (void)context;
    while (1) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        runtime_lock_wait();
        runtime_drain_pending_events_locked();
        uartruntime_core_process(&s_runtime_core);
        runtime_drain_pending_events_locked();
        runtime_report_state_change();
        runtime_unlock();
        runtime_try_drain_pending_events();
    }
}

int32_t uartruntime_init(void)
{
    board_control_uart_gpio_init();

    const uartruntime_io_t io = {
        .write_packet_try = runtime_write_packet_try,
        .context = NULL,
    };
    const int32_t link_result = uartruntime_core_init_with_console(
        &s_runtime_core, &io, consoleservice_get_spool());
    if (link_result != UARTLINK_OK) {
        CONSOLE_ERROR(UART, "Invalid link configuration");
        return link_result;
    }
    s_last_state = uartruntime_core_get_state(&s_runtime_core);
    s_rx_fault_pending = false;
    s_tx_ready_pending = false;
    s_reserved_tx_slot = NULL;

    s_runtime_mutex = xSemaphoreCreateMutexStatic(&s_runtime_mutex_storage);
    if (s_runtime_mutex == NULL) {
        CONSOLE_ERROR(UART, "Failed to create the runtime mutex");
        return -1;
    }
    s_blocking_tx_mutex = xSemaphoreCreateMutexStatic(
        &s_blocking_tx_mutex_storage);
    if (s_blocking_tx_mutex == NULL) {
        CONSOLE_ERROR(UART, "Failed to create the blocking TX mutex");
        return -1;
    }

    const uarttransport_config_t transport_config = {
        .device_name = board_control_uart()->device_name,
        .baudrate = UART_BAUDRATE,
        .receive = runtime_receive,
        .receive_fault = runtime_receive_fault,
        .transmit_ready = runtime_transmit_ready,
        .context = NULL,
    };
    const int32_t transport_result = uarttransport_init(&transport_config);
    if (transport_result != 0) {
        return transport_result;
    }

    /* The Crazyflie keeps its session when only the deck restarts. Tell it
     * that the deck has booted, so that it connects again. */
    runtime_lock_wait();
    const int32_t notice_result =
        uartruntime_core_send_boot_notice(&s_runtime_core);
    runtime_report_state_change();
    runtime_unlock();
    if (notice_result != UARTLINK_OK) {
        CONSOLE_ERROR(UART, "Failed to send the boot notice");
        return notice_result;
    }

    if (xTaskCreate(runtime_console_task,
                    "uart_console",
                    UART_CONSOLE_TASK_STACK_WORDS,
                    NULL,
                    TASK_PRIORITY_UART_CONSOLE,
                    &s_console_task) != pdPASS) {
        CONSOLE_ERROR(UART, "Failed to create the uart_console task");
        return -1;
    }
    /* Registration also wakes the task for output captured before startup. */
    consoleservice_set_output_callback(runtime_console_output_ready,
                                       s_console_task);
    return 0;
}

void uartruntime_submit_apiservice_response(const uint8_t *response,
                                         size_t response_len)
{
    if (s_runtime_mutex == NULL || s_console_task == NULL) {
        runtime_halt("API Service response submitted before runtime init!");
    }

    /* Only copy under the lock. The runtime task sends the response. */
    runtime_lock_wait();
    uartruntime_core_submit_apiservice_response(&s_runtime_core, response,
                                             response_len);
    runtime_report_state_change();
    runtime_unlock();
    xTaskNotifyGive(s_console_task);
}

bool uartruntime_submit_apiservice_notify(const uint8_t *message,
                                       size_t message_len)
{
    bool taken;

    if (s_runtime_mutex == NULL || s_console_task == NULL) {
        runtime_halt("API Service notification submitted before runtime init!");
    }

    /* Only copy under the lock. The runtime task sends the message. */
    runtime_lock_wait();
    taken = uartruntime_core_submit_apiservice_notify(&s_runtime_core, message,
                                                   message_len);
    runtime_unlock();
    if (taken) {
        xTaskNotifyGive(s_console_task);
    }
    return taken;
}

static bool runtime_send_arguments_are_valid(uint8_t service,
                                             const uint8_t *payload,
                                             uint16_t payload_len)
{
    return service == UARTRUNTIME_APISERVICE_HANDLE &&
           (payload_len == 0u || payload != NULL) &&
           payload_len <= UARTRUNTIME_MAX_PAYLOAD_BYTES;
}

uartruntime_tx_result_t uartruntime_send_wait(uint8_t service,
                                              const uint8_t *payload,
                                              uint16_t payload_len)
{
    if (!runtime_send_arguments_are_valid(service, payload, payload_len)) {
        runtime_halt("Invalid blocking TX arguments!");
    }
    if (s_runtime_mutex == NULL || s_blocking_tx_mutex == NULL) {
        runtime_halt("Blocking TX used before runtime init!");
    }
    configASSERT(runtime_send_arguments_are_valid(service,
                                                  payload,
                                                  payload_len));
    configASSERT(s_runtime_mutex != NULL);
    uarttransport_tx_slot_t slot = {0};
    runtime_lock_blocking_tx();

    while (1) {
        runtime_lock_wait();
        runtime_drain_pending_events_locked();
        s_reserved_tx_slot = slot.reserved ? &slot : NULL;
        const uartruntime_core_tx_result_t core_result =
            uartruntime_core_send_try(
                &s_runtime_core, service, payload, payload_len);
        s_reserved_tx_slot = NULL;
        runtime_drain_pending_events_locked();
        runtime_report_state_change();
        runtime_unlock();

        if (slot.reserved) {
            uarttransport_release_tx_slot(&slot);
        }
        runtime_try_drain_pending_events();
        if (core_result != UARTRUNTIME_CORE_TX_BUSY) {
            const uartruntime_tx_result_t result =
                runtime_map_core_tx_result(core_result, true);
            runtime_unlock_blocking_tx();
            return result;
        }
        uarttransport_wait_tx_slot(&slot);
    }
}

uartruntime_tx_result_t uartruntime_send_try(uint8_t service,
                                             const uint8_t *payload,
                                             uint16_t payload_len)
{
    if (!runtime_send_arguments_are_valid(service, payload, payload_len)) {
        runtime_halt("Invalid nonblocking TX arguments!");
    }
    if (s_runtime_mutex == NULL) {
        runtime_halt("Nonblocking TX used before runtime init!");
    }
    configASSERT(runtime_send_arguments_are_valid(service,
                                                  payload,
                                                  payload_len));
    configASSERT(s_runtime_mutex != NULL);
    if (xSemaphoreTake(s_runtime_mutex, 0u) != pdTRUE) {
        return UARTRUNTIME_TX_BUSY;
    }

    runtime_drain_pending_events_locked();
    const uartruntime_core_tx_result_t core_result =
        uartruntime_core_send_try(
            &s_runtime_core, service, payload, payload_len);
    const uartruntime_tx_result_t result =
        runtime_map_core_tx_result(core_result, false);
    runtime_drain_pending_events_locked();
    runtime_report_state_change();
    runtime_unlock();
    runtime_try_drain_pending_events();
    return result;
}

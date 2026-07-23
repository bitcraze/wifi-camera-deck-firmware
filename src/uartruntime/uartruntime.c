#include "uartruntime.h"

#include <stdint.h>
#include <stdio.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "board.h"
#include "uartlink.h"
#include "uartruntime_core.h"
#include "uarttransport.h"

#ifdef CONFIG_DISABLE_CONSOLE
#define printf(...) ((void)0)
#endif

#define UART_BAUDRATE 1000000u

static uartruntime_core_t s_runtime_core;
static uartlink_link_state_t s_last_state;
static StaticSemaphore_t s_runtime_mutex_storage;
static SemaphoreHandle_t s_runtime_mutex;
static volatile bool s_rx_fault_pending;

_Static_assert(UARTTRANSPORT_MAX_PACKET_BYTES >=
                   (UARTRUNTIME_MAX_PAYLOAD_BYTES + UARTLINK_FRAME_OVERHEAD),
               "UART transport packet capacity must fit the profile MTU");

_Noreturn static void runtime_halt(const char *message)
{
    (void)message;
    printf("[UART] %s\r\n", message);
    while (1) {}
}

static void runtime_write_packet_wait(void *context,
                                      const uint8_t *packet,
                                      uint16_t length)
{
    (void)context;
    uarttransport_send_wait(packet, length);
}

static bool runtime_write_packet_try(void *context,
                                     const uint8_t *packet,
                                     uint16_t length)
{
    (void)context;
    return uarttransport_send_try(packet, length);
}

static void runtime_report_state_change(void)
{
    const uartlink_link_state_t state =
        uartruntime_core_get_state(&s_runtime_core);
    if (state != s_last_state) {
        printf("[UART] link state %d\r\n", state);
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

static void runtime_apply_pending_rx_fault(void)
{
    taskENTER_CRITICAL();
    const bool pending = s_rx_fault_pending;
    s_rx_fault_pending = false;
    taskEXIT_CRITICAL();

    if (pending) {
        uartruntime_core_note_rx_overflow(&s_runtime_core);
    }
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
    runtime_apply_pending_rx_fault();
    uartruntime_core_receive(&s_runtime_core, bytes, length);
    runtime_apply_pending_rx_fault();
    runtime_report_state_change();
    runtime_unlock();
}

static void runtime_receive_fault(void *context,
                                  uarttransport_rx_fault_t fault)
{
    (void)context;
    (void)fault;

    taskENTER_CRITICAL();
    s_rx_fault_pending = true;
    taskEXIT_CRITICAL();

    if (xSemaphoreTake(s_runtime_mutex, 0u) == pdTRUE) {
        runtime_apply_pending_rx_fault();
        runtime_unlock();
    }
}

int32_t uartruntime_init(void)
{
    board_connector_uart1_gpio_init();

    const uartruntime_io_t io = {
        .write_packet_wait = runtime_write_packet_wait,
        .write_packet_try = runtime_write_packet_try,
        .context = NULL,
    };
    const int32_t link_result = uartruntime_core_init(&s_runtime_core, &io);
    if (link_result != UARTLINK_OK) {
        return link_result;
    }

    const uarttransport_config_t transport_config = {
        .device_name = CAMERA_DECK_CONTROL_UART_DEVICE,
        .baudrate = UART_BAUDRATE,
        .receive = runtime_receive,
        .receive_fault = runtime_receive_fault,
        .context = NULL,
    };
    const int32_t transport_result = uarttransport_init(&transport_config);
    if (transport_result != 0) {
        return transport_result;
    }

    s_last_state = uartruntime_core_get_state(&s_runtime_core);
    s_rx_fault_pending = false;
    return 0;
}

void uartruntime_start(void)
{
    printf("[UART] Camera Deck target started on connector UART1 (%s) "
           "TX=GPIO%u RX=GPIO%u at %u baud\r\n",
           CAMERA_DECK_CONTROL_UART_DEVICE,
           (unsigned int)CAMERA_DECK_CONNECTOR_UART1_TX_PIN,
           (unsigned int)CAMERA_DECK_CONNECTOR_UART1_RX_PIN,
           (unsigned int)UART_BAUDRATE);
    s_runtime_mutex = xSemaphoreCreateMutexStatic(&s_runtime_mutex_storage);
    if (s_runtime_mutex == NULL) {
        runtime_halt("Failed to create runtime mutex!");
    }
    uarttransport_start();
}

static bool runtime_send_arguments_are_valid(uint8_t service,
                                             const uint8_t *payload,
                                             uint16_t payload_len)
{
    return service == UARTRUNTIME_CONTROL_SERVICE_HANDLE &&
           (payload_len == 0u || payload != NULL) &&
           payload_len <= UARTRUNTIME_MAX_PAYLOAD_BYTES;
}

uartruntime_tx_result_t uartruntime_send_wait(uint8_t service,
                                              const uint8_t *payload,
                                              uint16_t payload_len)
{
    configASSERT(runtime_send_arguments_are_valid(service,
                                                  payload,
                                                  payload_len));
    configASSERT(s_runtime_mutex != NULL);
    runtime_lock_wait();
    runtime_apply_pending_rx_fault();
    const uartruntime_core_tx_result_t core_result =
        uartruntime_core_send_wait(
            &s_runtime_core, service, payload, payload_len);
    const uartruntime_tx_result_t result =
        runtime_map_core_tx_result(core_result, true);
    runtime_apply_pending_rx_fault();
    runtime_unlock();
    return result;
}

uartruntime_tx_result_t uartruntime_send_try(uint8_t service,
                                             const uint8_t *payload,
                                             uint16_t payload_len)
{
    configASSERT(runtime_send_arguments_are_valid(service,
                                                  payload,
                                                  payload_len));
    configASSERT(s_runtime_mutex != NULL);
    if (xSemaphoreTake(s_runtime_mutex, 0u) != pdTRUE) {
        return UARTRUNTIME_TX_BUSY;
    }

    runtime_apply_pending_rx_fault();
    const uartruntime_core_tx_result_t core_result =
        uartruntime_core_send_try(
            &s_runtime_core, service, payload, payload_len);
    const uartruntime_tx_result_t result =
        runtime_map_core_tx_result(core_result, false);
    runtime_apply_pending_rx_fault();
    runtime_unlock();
    return result;
}

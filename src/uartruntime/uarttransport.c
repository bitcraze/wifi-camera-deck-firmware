#include "uarttransport.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "qcc74x_irq.h"
#include "qcc74x_uart.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include "app_config.h"
#include "consoleservice.h"
#include "uarttransport_rx_ring.h"

#define UARTTRANSPORT_RX_RING_BYTES 1024u
#define UARTTRANSPORT_RX_CHUNK_BYTES 64u
#define UARTTRANSPORT_TASK_STACK_WORDS 1024u
#define UARTTRANSPORT_TX_FIFO_THRESHOLD 7u
#define UARTTRANSPORT_RX_FIFO_THRESHOLD 7u

typedef struct uarttransport_packet_t {
    uint16_t length;
    uint8_t bytes[UARTTRANSPORT_MAX_PACKET_BYTES];
} uarttransport_packet_t;

static uarttransport_config_t s_config;
static struct qcc74x_device_s *s_uart;

static StaticQueue_t s_tx_queue_state;
static uint8_t s_tx_queue_storage[
    UARTTRANSPORT_TX_QUEUE_SLOTS * sizeof(uarttransport_packet_t)];
static QueueHandle_t s_tx_queue;
static StaticSemaphore_t s_tx_slots_state;
static SemaphoreHandle_t s_tx_slots;

static TaskHandle_t s_tx_task;
static TaskHandle_t s_rx_task;
static uarttransport_packet_t s_tx_active_packet;
static volatile uint16_t s_tx_offset;
static volatile bool s_tx_active;
static volatile bool s_tx_invariant_fault;

static uarttransport_rx_ring_t s_rx_ring;
static uint8_t s_rx_ring_storage[UARTTRANSPORT_RX_RING_BYTES];
static volatile uint32_t s_rx_parity_faults;
static volatile uint32_t s_rx_framing_faults;

_Noreturn static void uarttransport_halt(const char *message)
{
    CONSOLE_ERROR(UART, "Internal error, stopped: %s", message);
    while (1) {}
}

static void uarttransport_notify_rx_from_isr(BaseType_t *higher_priority_woken)
{
    if (s_rx_task != NULL) {
        vTaskNotifyGiveFromISR(s_rx_task, higher_priority_woken);
    }
}

static void uarttransport_drain_rx_fifo_from_isr(void)
{
    while (qcc74x_uart_rxavailable(s_uart)) {
        const int32_t ch = qcc74x_uart_getchar(s_uart);
        if (ch < 0) {
            break;
        }
        (void)uarttransport_rx_ring_push(&s_rx_ring, (uint8_t)ch);
    }
}

static bool uarttransport_fill_tx_fifo(void)
{
    if (!s_tx_active) {
        qcc74x_uart_txint_mask(s_uart, true);
        return false;
    }

    while (s_tx_offset < s_tx_active_packet.length &&
           qcc74x_uart_txready(s_uart)) {
        const int32_t result = qcc74x_uart_putchar(
            s_uart, s_tx_active_packet.bytes[s_tx_offset]);
        if (result < 0) {
            s_tx_invariant_fault = true;
            qcc74x_uart_txint_mask(s_uart, true);
            return false;
        }
        s_tx_offset++;
    }

    if (s_tx_offset == s_tx_active_packet.length) {
        qcc74x_uart_txint_mask(s_uart, true);
        s_tx_active = false;
        return true;
    }
    return false;
}

static void uarttransport_isr(int irq, void *arg)
{
    (void)irq;
    (void)arg;
    BaseType_t higher_priority_woken = pdFALSE;
    const uint32_t status = qcc74x_uart_get_intstatus(s_uart);

    if ((status & UART_INTSTS_RX_FIFO) != 0u) {
        uarttransport_drain_rx_fifo_from_isr();
        uarttransport_notify_rx_from_isr(&higher_priority_woken);
    }

    if ((status & UART_INTSTS_RTO) != 0u) {
        qcc74x_uart_int_clear(s_uart, UART_INTCLR_RTO);
        uarttransport_drain_rx_fifo_from_isr();
        uarttransport_notify_rx_from_isr(&higher_priority_woken);
    }

    if ((status & UART_INTSTS_RX_END) != 0u) {
        qcc74x_uart_int_clear(s_uart, UART_INTCLR_RX_END);
    }

    if ((status & UART_INTSTS_PCE) != 0u) {
        qcc74x_uart_int_clear(s_uart, UART_INTCLR_PCE);
        s_rx_parity_faults++;
        uarttransport_drain_rx_fifo_from_isr();
        uarttransport_notify_rx_from_isr(&higher_priority_woken);
    }

    if ((status & UART_INTSTS_RX_FER) != 0u) {
        (void)qcc74x_uart_feature_control(s_uart, UART_CMD_CLR_RX_FIFO, 0u);
        s_rx_framing_faults++;
        uarttransport_notify_rx_from_isr(&higher_priority_woken);
    }

    if ((status & UART_INTSTS_TX_FER) != 0u) {
        s_tx_invariant_fault = true;
        qcc74x_uart_txint_mask(s_uart, true);
        (void)qcc74x_uart_feature_control(s_uart, UART_CMD_CLR_TX_FIFO, 0u);
        if (s_tx_task != NULL) {
            vTaskNotifyGiveFromISR(s_tx_task, &higher_priority_woken);
        }
    }

#if !defined(QCC74x_undef)
    if ((status & UART_INTSTS_RX_LSE) != 0u) {
        qcc74x_uart_int_clear(s_uart, UART_INTCLR_RX_LSE);
        uarttransport_rx_ring_note_overflow(&s_rx_ring);
        uarttransport_drain_rx_fifo_from_isr();
        uarttransport_notify_rx_from_isr(&higher_priority_woken);
    }
#endif

    if ((status & UART_INTSTS_TX_FIFO) != 0u) {
        const bool complete = uarttransport_fill_tx_fifo();
        if ((complete || s_tx_invariant_fault) && s_tx_task != NULL) {
            vTaskNotifyGiveFromISR(s_tx_task, &higher_priority_woken);
        }
    }

    portYIELD_FROM_ISR(higher_priority_woken);
}

static void uarttransport_tx_task(void *arg)
{
    (void)arg;
    uarttransport_packet_t packet;

    /* RX releases TX only after the shared UART ISR is installed and enabled. */
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    while (1) {
        if (xQueueReceive(s_tx_queue, &packet, portMAX_DELAY) != pdPASS) {
            uarttransport_halt("Failed to receive from TX queue!");
        }
        if (xSemaphoreGive(s_tx_slots) != pdTRUE) {
            uarttransport_halt("Failed to release TX queue slot!");
        }
        if (s_config.transmit_ready != NULL) {
            s_config.transmit_ready(s_config.context);
        }
        if (s_tx_invariant_fault) {
            uarttransport_halt("TX hardware invariant failure!");
        }

        taskENTER_CRITICAL();
        if (s_tx_active) {
            taskEXIT_CRITICAL();
            uarttransport_halt("TX state invariant failure!");
        }
        s_tx_active_packet = packet;
        s_tx_offset = 0u;
        s_tx_active = true;
        const bool complete = uarttransport_fill_tx_fifo();
        if (!complete && !s_tx_invariant_fault) {
            qcc74x_uart_txint_mask(s_uart, false);
        }
        taskEXIT_CRITICAL();

        if (!complete && !s_tx_invariant_fault) {
            (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        }
        if (s_tx_invariant_fault) {
            uarttransport_halt("TX hardware invariant failure!");
        }
    }
}

static void uarttransport_rx_task(void *arg)
{
    (void)arg;
    uint8_t chunk[UARTTRANSPORT_RX_CHUNK_BYTES];
    uint32_t observed_overflows = 0u;
    uint32_t observed_parity_faults = 0u;
    uint32_t observed_framing_faults = 0u;

    qcc74x_irq_attach(s_uart->irq_num, uarttransport_isr, NULL);
    qcc74x_irq_enable(s_uart->irq_num);
    qcc74x_uart_rxint_mask(s_uart, false);
    qcc74x_uart_errint_mask(s_uart, false);
    xTaskNotifyGive(s_tx_task);

    while (1) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        uint16_t length;
        do {
            length = 0u;
            while (length < sizeof(chunk) &&
                   uarttransport_rx_ring_pop(&s_rx_ring, &chunk[length])) {
                length++;
            }

            if (length > 0u) {
                if (s_config.receive != NULL) {
                    s_config.receive(s_config.context, chunk, length);
                }
            }
        } while (length == sizeof(chunk));

        const uint32_t overflows =
            uarttransport_rx_ring_get_overflows(&s_rx_ring);
        if (overflows != observed_overflows) {
            observed_overflows = overflows;
            if (s_config.receive_fault != NULL) {
                s_config.receive_fault(s_config.context,
                                       UARTTRANSPORT_RX_FAULT_OVERFLOW);
            }
        }
        if (s_rx_parity_faults != observed_parity_faults) {
            observed_parity_faults = s_rx_parity_faults;
            if (s_config.receive_fault != NULL) {
                s_config.receive_fault(s_config.context,
                                       UARTTRANSPORT_RX_FAULT_PARITY);
            }
        }
        if (s_rx_framing_faults != observed_framing_faults) {
            observed_framing_faults = s_rx_framing_faults;
            if (s_config.receive_fault != NULL) {
                s_config.receive_fault(s_config.context,
                                       UARTTRANSPORT_RX_FAULT_FRAMING);
            }
        }
    }
}

int32_t uarttransport_init(const uarttransport_config_t *config)
{
    if (config == NULL || config->device_name == NULL ||
        config->baudrate == 0u || config->receive == NULL) {
        return -1;
    }

    memset(&s_config, 0, sizeof(s_config));
    s_config = *config;
    s_uart = qcc74x_device_get_by_name(config->device_name);
    if (s_uart == NULL) {
        return -1;
    }

    struct qcc74x_uart_config_s uart_config = {0};
    uart_config.baudrate = config->baudrate;
    uart_config.data_bits = UART_DATA_BITS_8;
    uart_config.stop_bits = UART_STOP_BITS_1;
    uart_config.parity = UART_PARITY_NONE;
    uart_config.flow_ctrl = 0;
    uart_config.tx_fifo_threshold = UARTTRANSPORT_TX_FIFO_THRESHOLD;
    uart_config.rx_fifo_threshold = UARTTRANSPORT_RX_FIFO_THRESHOLD;
    uart_config.bit_order = UART_LSB_FIRST;

    uarttransport_rx_ring_init(&s_rx_ring, s_rx_ring_storage,
                               sizeof(s_rx_ring_storage));
    s_tx_active = false;
    s_tx_invariant_fault = false;
    s_rx_parity_faults = 0u;
    s_rx_framing_faults = 0u;
    qcc74x_uart_init(s_uart, &uart_config);
    qcc74x_uart_txint_mask(s_uart, true);
    qcc74x_uart_rxint_mask(s_uart, true);
    qcc74x_uart_errint_mask(s_uart, true);

    s_tx_queue = xQueueCreateStatic(
        UARTTRANSPORT_TX_QUEUE_SLOTS,
        sizeof(uarttransport_packet_t),
        s_tx_queue_storage,
        &s_tx_queue_state);
    if (s_tx_queue == NULL) {
        CONSOLE_ERROR(UART, "Failed to create the TX queue");
        return -1;
    }
    s_tx_slots = xSemaphoreCreateCountingStatic(
        UARTTRANSPORT_TX_QUEUE_SLOTS,
        UARTTRANSPORT_TX_QUEUE_SLOTS,
        &s_tx_slots_state);
    if (s_tx_slots == NULL) {
        CONSOLE_ERROR(UART, "Failed to create the TX slot semaphore");
        return -1;
    }
    if (xTaskCreate(uarttransport_tx_task,
                    "uart-tx",
                    UARTTRANSPORT_TASK_STACK_WORDS,
                    NULL,
                    TASK_PRIORITY_UART_TX,
                    &s_tx_task) != pdPASS) {
        CONSOLE_ERROR(UART, "Failed to create the uart-tx task");
        return -1;
    }
    if (xTaskCreate(uarttransport_rx_task,
                    "uart-rx",
                    UARTTRANSPORT_TASK_STACK_WORDS,
                    NULL,
                    TASK_PRIORITY_UART_RX,
                    &s_rx_task) != pdPASS) {
        CONSOLE_ERROR(UART, "Failed to create the uart-rx task");
        return -1;
    }
    return 0;
}

static void uarttransport_validate_packet(const uint8_t *packet,
                                          uint16_t length)
{
    if (packet == NULL || length == 0u ||
        length > UARTTRANSPORT_MAX_PACKET_BYTES) {
        uarttransport_halt("Invalid TX packet!");
    }
    configASSERT(packet != NULL);
    configASSERT(length > 0u);
    configASSERT(length <= UARTTRANSPORT_MAX_PACKET_BYTES);
}

static uarttransport_packet_t uarttransport_make_packet(
    const uint8_t *packet, uint16_t length)
{
    uarttransport_validate_packet(packet, length);

    uarttransport_packet_t queued = { .length = length };
    memcpy(queued.bytes, packet, length);
    return queued;
}

void uarttransport_wait_tx_slot(uarttransport_tx_slot_t *slot)
{
    if (slot == NULL || slot->reserved || s_tx_slots == NULL) {
        uarttransport_halt("Invalid TX slot reservation!");
    }
    if (xSemaphoreTake(s_tx_slots, portMAX_DELAY) != pdTRUE) {
        uarttransport_halt("Failed to reserve blocking TX queue slot!");
    }
    slot->reserved = true;
}

bool uarttransport_try_tx_slot(uarttransport_tx_slot_t *slot)
{
    if (slot == NULL || slot->reserved || s_tx_slots == NULL) {
        uarttransport_halt("Invalid TX slot reservation!");
    }
    if (xSemaphoreTake(s_tx_slots, 0u) != pdTRUE) {
        return false;
    }
    slot->reserved = true;
    return true;
}

void uarttransport_send_tx_slot(uarttransport_tx_slot_t *slot,
                                const uint8_t *packet,
                                uint16_t length)
{
    if (slot == NULL || !slot->reserved || s_tx_queue == NULL) {
        uarttransport_halt("Invalid reserved TX queue send!");
    }
    const uarttransport_packet_t queued =
        uarttransport_make_packet(packet, length);
    if (xQueueSend(s_tx_queue, &queued, 0u) != pdPASS) {
        uarttransport_halt("Failed to commit reserved TX queue slot!");
    }
    slot->reserved = false;
}

void uarttransport_release_tx_slot(uarttransport_tx_slot_t *slot)
{
    if (slot == NULL || !slot->reserved || s_tx_slots == NULL) {
        uarttransport_halt("Invalid TX slot release!");
    }
    if (xSemaphoreGive(s_tx_slots) != pdTRUE) {
        uarttransport_halt("Failed to release reserved TX queue slot!");
    }
    slot->reserved = false;
}

void uarttransport_send_wait(const uint8_t *packet, uint16_t length)
{
    uarttransport_validate_packet(packet, length);
    uarttransport_tx_slot_t slot = {0};
    uarttransport_wait_tx_slot(&slot);
    uarttransport_send_tx_slot(&slot, packet, length);
}

bool uarttransport_send_try(const uint8_t *packet, uint16_t length)
{
    uarttransport_validate_packet(packet, length);
    uarttransport_tx_slot_t slot = {0};
    if (!uarttransport_try_tx_slot(&slot)) {
        return false;
    }
    uarttransport_send_tx_slot(&slot, packet, length);
    return true;
}

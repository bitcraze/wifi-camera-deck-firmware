#include "uartruntime.h"

#include <stdint.h>
#include <stdio.h>

#include "FreeRTOS.h"
#include "qcc74x_irq.h"
#include "qcc74x_uart.h"
#include "task.h"

#include "app_config.h"
#include "board.h"
#include "uartruntime_core.h"
#include "uartruntime_rx_ring.h"

#ifdef CONFIG_DISABLE_CONSOLE
#define printf(...) ((void)0)
#endif

#define UART_BAUDRATE 1000000u
#define UART_TASK_STACK_WORDS 1024u
#define UART_TASK_PERIOD_MS 1u
#define UART_STATUS_PERIOD_MS 5000u
/*
 * At 1 Mbaud 8N1, 1024 bytes is about 10 ms of wire time. The MVP runtime
 * intentionally treats RX overflow as a link fault so an overload is visible
 * during bring-up instead of silently corrupting the protocol stream.
 */
#define UART_RX_RING_BYTES 1024u

static struct qcc74x_device_s *s_uart_device;
static uartruntime_core_t s_runtime_core;
static uartruntime_rx_ring_t s_rx_ring;
static uint8_t s_rx_ring_storage[UART_RX_RING_BYTES];
static volatile uint32_t s_uart_tx_faults;

static void runtime_uart_drain_rx_fifo(void)
{
    while (qcc74x_uart_rxavailable(s_uart_device)) {
        const int32_t ch = qcc74x_uart_getchar(s_uart_device);
        if (ch < 0) {
            break;
        }
        (void)uartruntime_rx_ring_push(&s_rx_ring, (uint8_t)ch);
    }
}

/* qcc74x_irq_attach expects irq_callback, which takes plain int. */
static void runtime_uart_isr(int irq, void *arg)
{
    (void)irq;
    (void)arg;

    const uint32_t intstatus = qcc74x_uart_get_intstatus(s_uart_device);

    if ((intstatus & UART_INTSTS_RX_FIFO) != 0u) {
        runtime_uart_drain_rx_fifo();
    }

    if ((intstatus & UART_INTSTS_RTO) != 0u) {
        qcc74x_uart_int_clear(s_uart_device, UART_INTCLR_RTO);
        runtime_uart_drain_rx_fifo();
    }

    if ((intstatus & UART_INTSTS_RX_END) != 0u) {
        qcc74x_uart_int_clear(s_uart_device, UART_INTCLR_RX_END);
    }

    if ((intstatus & (UART_INTSTS_PCE | UART_INTSTS_RX_FER)) != 0u) {
        qcc74x_uart_int_clear(s_uart_device, UART_INTCLR_PCE);
        uartruntime_rx_ring_note_overflow(&s_rx_ring);
        if ((intstatus & UART_INTSTS_RX_FER) != 0u) {
            (void)qcc74x_uart_feature_control(s_uart_device, UART_CMD_CLR_RX_FIFO, 0u);
        } else {
            runtime_uart_drain_rx_fifo();
        }
    }

    if ((intstatus & UART_INTSTS_TX_FER) != 0u) {
        (void)qcc74x_uart_feature_control(s_uart_device, UART_CMD_CLR_TX_FIFO, 0u);
        s_uart_tx_faults++;
    }
#if !defined(QCC74x_undef)
    if ((intstatus & UART_INTSTS_RX_LSE) != 0u) {
        qcc74x_uart_int_clear(s_uart_device, UART_INTCLR_RX_LSE);
        uartruntime_rx_ring_note_overflow(&s_rx_ring);
        runtime_uart_drain_rx_fifo();
    }
#endif
}

static bool runtime_uart_read_byte(void *context, uint8_t *byte)
{
    (void)context;
    return uartruntime_rx_ring_pop(&s_rx_ring, byte);
}

static uint32_t runtime_uart_get_rx_overflows(void *context)
{
    (void)context;
    /*
     * The core turns an increased overflow counter into Link Fault while the
     * link is active. If this trips under camera/WiFi load, increase buffering,
     * scheduling priority, or move to a DMA/flow-control backed RX path.
     */
    return uartruntime_rx_ring_get_overflows(&s_rx_ring);
}

static uint32_t runtime_uart_get_tx_faults(void *context)
{
    (void)context;
    return s_uart_tx_faults;
}

static bool runtime_uart_write_bytes(void *context, const uint8_t *bytes, size_t length)
{
    struct qcc74x_device_s *uart = (struct qcc74x_device_s *)context;

    if (length == 0u) {
        return true;
    }

    return qcc74x_uart_put_block(uart, (uint8_t *)bytes, (uint32_t)length) == 0;
}

static void runtime_uart_init(void)
{
    struct qcc74x_uart_config_s cfg = {0};

    board_connector_uart1_gpio_init();
    s_uart_device = qcc74x_device_get_by_name(CAMERA_DECK_CONTROL_UART_DEVICE);

    cfg.baudrate = UART_BAUDRATE;
    cfg.data_bits = UART_DATA_BITS_8;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.parity = UART_PARITY_NONE;
    cfg.flow_ctrl = 0;
    cfg.tx_fifo_threshold = 7;
    cfg.rx_fifo_threshold = 7;
    cfg.bit_order = UART_LSB_FIRST;

    uartruntime_rx_ring_init(&s_rx_ring, s_rx_ring_storage, sizeof(s_rx_ring_storage));
    s_uart_tx_faults = 0u;
    qcc74x_uart_init(s_uart_device, &cfg);
    qcc74x_uart_rxint_mask(s_uart_device, false);
    qcc74x_uart_errint_mask(s_uart_device, false);
    qcc74x_irq_attach(s_uart_device->irq_num, runtime_uart_isr, NULL);
    qcc74x_irq_enable(s_uart_device->irq_num);
}

static void uartruntime_task(void *arg)
{
    (void)arg;
    uartlink_link_state_t last_state = UARTLINK_LINK_INACTIVE;
    TickType_t last_status_tick = xTaskGetTickCount();

    printf("[UART] Camera Deck target started on connector UART1 (%s) TX=GPIO%u RX=GPIO%u at %u baud\r\n",
           CAMERA_DECK_CONTROL_UART_DEVICE,
           (unsigned int)CAMERA_DECK_CONNECTOR_UART1_TX_PIN,
           (unsigned int)CAMERA_DECK_CONNECTOR_UART1_RX_PIN,
           (unsigned int)UART_BAUDRATE);

    while (1) {
        const TickType_t now = xTaskGetTickCount();
        const uartlink_link_counters_t *counters;
        const uartlink_link_state_t state_before =
            uartruntime_core_get_state(&s_runtime_core);

        uartruntime_core_step(&s_runtime_core);

        const uartlink_link_state_t state_after =
            uartruntime_core_get_state(&s_runtime_core);
        if (state_after != state_before || state_after != last_state) {
            printf("[UART] link state %d\r\n", state_after);
            last_state = state_after;
        }

        if ((now - last_status_tick) >= pdMS_TO_TICKS(UART_STATUS_PERIOD_MS)) {
            counters = uartruntime_core_get_counters(&s_runtime_core);
            if (counters != NULL) {
                printf("[UART] state=%d rx=%u tx=%u rxB=%u txB=%u rx_ovf=%u crc=%u faults=%u "
                       "tx_fail=%u ctl_rxcred=%u ctl_open_attempt=%u "
                       "ctl_open_ok=%u ctl_open_fail=%u\r\n",
                       state_after,
                       (unsigned int)counters->rx_frames,
                       (unsigned int)counters->tx_frames,
                       (unsigned int)uartruntime_core_get_rx_bytes(&s_runtime_core),
                       (unsigned int)uartruntime_core_get_tx_bytes(&s_runtime_core),
                       (unsigned int)uartruntime_core_get_rx_overflows(&s_runtime_core),
                       (unsigned int)counters->rx_crc_errors,
                       (unsigned int)counters->link_faults,
                       (unsigned int)uartruntime_core_get_write_failures(&s_runtime_core),
                       (unsigned int)uartruntime_core_get_control_rx_advertised_credit(
                           &s_runtime_core),
                       (unsigned int)uartruntime_core_get_control_credit_open_attempts(
                           &s_runtime_core),
                       (unsigned int)uartruntime_core_get_control_credit_open_successes(
                           &s_runtime_core),
                       (unsigned int)uartruntime_core_get_control_credit_open_failures(
                           &s_runtime_core));
            }
            last_status_tick = now;
        }

        vTaskDelay(pdMS_TO_TICKS(UART_TASK_PERIOD_MS));
    }
}

int32_t uartruntime_init(void)
{
    const uartruntime_io_t io = {
        .read_byte = runtime_uart_read_byte,
        .write_bytes = runtime_uart_write_bytes,
        .get_rx_overflows = runtime_uart_get_rx_overflows,
        .get_tx_faults = runtime_uart_get_tx_faults,
        .context = NULL,
    };
    runtime_uart_init();
    uartruntime_io_t configured_io = io;
    configured_io.context = s_uart_device;
    return uartruntime_core_init(&s_runtime_core, &configured_io);
}

void uartruntime_start(void)
{
    if (xTaskCreate(uartruntime_task,
                    "uartruntime",
                    UART_TASK_STACK_WORDS,
                    NULL,
                    TASK_PRIORITY_UART,
                    NULL) != pdPASS) {
        printf("[UART] Failed to create UART runtime task\r\n");
        while (1) {
        }
    }
}

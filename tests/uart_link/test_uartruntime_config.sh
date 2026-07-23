#!/usr/bin/env sh
set -eu

grep -Eq '^#define UART_BAUDRATE 1000000u$' src/uartruntime/uartruntime.c

python3 - <<'PY'
from pathlib import Path

runtime = Path("src/uartruntime/uartruntime.c").read_text()
transport = Path("src/uarttransport/uarttransport.c").read_text()

assert "uartruntime_core_step" not in runtime
assert "vTaskDelay" not in runtime
assert "qcc74x_uart_put_block" not in runtime
assert ".write_packet_wait = runtime_write_packet_wait" in runtime
assert ".write_packet_try = runtime_write_packet_try" in runtime
assert "xSemaphoreCreateMutexStatic" in runtime
assert "uartruntime_core_send_wait" in runtime
assert "uartruntime_core_send_try" in runtime
fault_callback = runtime[
    runtime.index("static void runtime_receive_fault"):
    runtime.index("int32_t uartruntime_init")
]
assert "xSemaphoreTake(s_runtime_mutex, 0u)" in fault_callback
assert "portMAX_DELAY" not in fault_callback
assert "xQueueSend(s_tx_queue, &queued, portMAX_DELAY)" in transport
assert "UART_INTSTS_TX_FIFO" in transport
tx_task = transport[
    transport.index("static void uarttransport_tx_task"):
    transport.index("static void uarttransport_rx_task")
]
assert "uarttransport_fill_tx_fifo()" in tx_task
assert (
    tx_task.index("ulTaskNotifyTake(pdTRUE, portMAX_DELAY)")
    < tx_task.index("while (1)")
)
rx_task = transport[
    transport.index("static void uarttransport_rx_task"):
    transport.index("int32_t uarttransport_init")
]
assert rx_task.index("qcc74x_irq_enable") < rx_task.index("xTaskNotifyGive(s_tx_task)")
assert "s_tx_invariant_fault = true;" in transport
PY

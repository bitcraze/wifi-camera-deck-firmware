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
assert ".write_packet_try = runtime_write_packet_try" in runtime
assert ".transmit_ready = runtime_transmit_ready" in runtime
assert "xSemaphoreCreateMutexStatic" in runtime
assert "uartruntime_core_send_try" in runtime
assert "uarttransport_wait_tx_slot" in runtime
assert "RUNTIME_FLUSH_WAIT" not in Path(
    "src/uartruntime/uartruntime_core.c"
).read_text()
fault_callback = runtime[
    runtime.index("static void runtime_receive_fault"):
    runtime.index("static void runtime_console_output_ready")
]
assert "runtime_try_drain_pending_events()" in fault_callback
assert "portMAX_DELAY" not in fault_callback
assert "xSemaphoreTake(s_tx_slots, portMAX_DELAY)" in transport
assert "xQueueSend(s_tx_queue, &queued, 0u)" in transport
assert "uarttransport_halt(\"Invalid TX packet!\")" in transport
send_try = transport[transport.index("bool uarttransport_send_try"):]
assert send_try.index("uarttransport_validate_packet") < send_try.index(
    "uarttransport_try_tx_slot"
)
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

#!/usr/bin/env sh
set -eu

grep -Eq '^#define UART_BAUDRATE 1000000u$' src/uartruntime/uartruntime.c

python3 - <<'PY'
from pathlib import Path

runtime = Path("src/uartruntime/uartruntime.c").read_text()
start = runtime.index("if ((intstatus & UART_INTSTS_TX_FER) != 0u)")
end = runtime.index("#if !defined(QCC74x_undef)", start)
tx_fer = runtime[start:end]

assert "s_uart_tx_faults++;" in tx_fer
assert "uartruntime_rx_ring_note_overflow" not in tx_fer
assert ".get_tx_faults = runtime_uart_get_tx_faults" in runtime
PY

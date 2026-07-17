#!/usr/bin/env sh
set -eu

grep -Eq '^#define UART_BAUDRATE 1000000u$' src/uartruntime/uartruntime.c

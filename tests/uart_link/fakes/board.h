#pragma once

#include "board_control_uart.h"

const board_control_uart_t *board_control_uart(void);
void board_control_uart_gpio_init(void);

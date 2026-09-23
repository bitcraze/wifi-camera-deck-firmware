#pragma once

#define CAMERA_DECK_CONTROL_UART_DEVICE "fake-uart"
#define CAMERA_DECK_CONNECTOR_UART1_TX_PIN 0u
#define CAMERA_DECK_CONNECTOR_UART1_RX_PIN 1u
void board_connector_uart1_gpio_init(void);

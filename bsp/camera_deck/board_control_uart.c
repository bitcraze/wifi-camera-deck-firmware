#include "board_control_uart.h"

#include "board_pins.h"

static const board_control_uart_t s_connector_uart1 = {
    .device_name = CAMERA_DECK_CONNECTOR_UART1_DEVICE_NAME,
    .tx_pin = CAMERA_DECK_CONNECTOR_UART1_TX_PIN,
    .rx_pin = CAMERA_DECK_CONNECTOR_UART1_RX_PIN,
};

static const board_control_uart_t s_connector_uart2 = {
    .device_name = CAMERA_DECK_CONNECTOR_UART2_DEVICE_NAME,
    .tx_pin = CAMERA_DECK_CONNECTOR_UART2_TX_PIN,
    .rx_pin = CAMERA_DECK_CONNECTOR_UART2_RX_PIN,
};

const board_control_uart_t *board_control_uart_for_sel(bool uart_sel_high)
{
    return uart_sel_high ? &s_connector_uart1 : &s_connector_uart2;
}

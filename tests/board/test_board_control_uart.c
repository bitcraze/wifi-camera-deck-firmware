#include <assert.h>
#include <stdbool.h>
#include <string.h>

#include "board_control_uart.h"
#include "board_pins.h"

int main(void)
{
    /* UART_SEL LOW (or undriven, pulled down by the QCC) selects connector UART2. */
    const board_control_uart_t *uart2 = board_control_uart_for_sel(false);
    assert(strcmp(uart2->device_name, CAMERA_DECK_CONNECTOR_UART2_DEVICE_NAME) == 0);
    assert(uart2->tx_pin == CAMERA_DECK_CONNECTOR_UART2_TX_PIN);
    assert(uart2->rx_pin == CAMERA_DECK_CONNECTOR_UART2_RX_PIN);

    /* UART_SEL HIGH selects connector UART1. */
    const board_control_uart_t *uart1 = board_control_uart_for_sel(true);
    assert(strcmp(uart1->device_name, CAMERA_DECK_CONNECTOR_UART1_DEVICE_NAME) == 0);
    assert(uart1->tx_pin == CAMERA_DECK_CONNECTOR_UART1_TX_PIN);
    assert(uart1->rx_pin == CAMERA_DECK_CONNECTOR_UART1_RX_PIN);
    return 0;
}

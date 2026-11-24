#ifndef CAMERA_DECK_BOARD_CONTROL_UART_H
#define CAMERA_DECK_BOARD_CONTROL_UART_H

#include <stdbool.h>
#include <stdint.h>

/*
 * A connector UART that can carry the Crazyflie control link. The deck
 * controller picks one through the UART_SEL line (QCC GPIO20), sampled once at
 * boot.
 */
typedef struct {
    const char *device_name;    /* QCC device name */
    uint8_t tx_pin;
    uint8_t rx_pin;
} board_control_uart_t;

/*
 * UART_SEL LOW, or undriven (pulled down by the QCC), selects connector UART2
 * (GPIO0/1). UART_SEL HIGH selects connector UART1 (GPIO21/22), the QCC ROM
 * bootloader UART.
 */
const board_control_uart_t *board_control_uart_for_sel(bool uart_sel_high);

#endif /* CAMERA_DECK_BOARD_CONTROL_UART_H */

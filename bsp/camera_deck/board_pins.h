#ifndef CAMERA_DECK_BOARD_PINS_H
#define CAMERA_DECK_BOARD_PINS_H

#define CAMERA_DECK_CONNECTOR_UART2_RX_PIN 0u
#define CAMERA_DECK_CONNECTOR_UART2_TX_PIN 1u
#define CAMERA_DECK_LED_RED_GREEN_PIN      10u
#define CAMERA_DECK_LED_ORANGE_PIN         11u
#define CAMERA_DECK_CAMERA_I2C_SCL_PIN     16u
#define CAMERA_DECK_CAMERA_I2C_SDA_PIN     17u
/*
 * Input from the deck controller (UART_SEL, deck-ctrl PA0) selecting the
 * connector UART used for the Crazyflie control link. Sampled once at boot
 * with the QCC pull-down enabled: LOW or undriven selects connector UART2
 * (the default), HIGH selects connector UART1.
 */
#define CAMERA_DECK_UART_SEL_PIN           20u
/*
 * Connector UART1 is also the QCC ROM ISP UART that the Crazyflie uses to
 * flash the deck. The application only routes a UART to these pins when
 * UART_SEL selects it; otherwise board_init() parks them as floating inputs.
 */
#define CAMERA_DECK_CONNECTOR_UART1_TX_PIN 21u
#define CAMERA_DECK_CONNECTOR_UART1_RX_PIN 22u

/* Connector numbering is external and does not match QCC peripheral numbering. */
#define CAMERA_DECK_CONNECTOR_UART1_DEVICE_NAME "uart1"
#define CAMERA_DECK_CONNECTOR_UART2_DEVICE_NAME "uart0"

#endif /* CAMERA_DECK_BOARD_PINS_H */

#include <assert.h>
#include <string.h>

#include "board_pins.h"

int main(void)
{
    assert(CAMERA_DECK_CONNECTOR_UART2_RX_PIN == 0u);
    assert(CAMERA_DECK_CONNECTOR_UART2_TX_PIN == 1u);
    assert(CAMERA_DECK_LED_RED_GREEN_PIN == 10u);
    assert(CAMERA_DECK_LED_ORANGE_PIN == 11u);
    assert(CAMERA_DECK_CAMERA_I2C_SCL_PIN == 16u);
    assert(CAMERA_DECK_CAMERA_I2C_SDA_PIN == 17u);
    assert(CAMERA_DECK_UART_SEL_PIN == 20u);
    assert(CAMERA_DECK_CONNECTOR_UART1_TX_PIN == 21u);
    assert(CAMERA_DECK_CONNECTOR_UART1_RX_PIN == 22u);

    assert(strcmp(CAMERA_DECK_CONNECTOR_UART1_DEVICE_NAME, "uart1") == 0);
    assert(strcmp(CAMERA_DECK_CONNECTOR_UART2_DEVICE_NAME, "uart0") == 0);
    return 0;
}

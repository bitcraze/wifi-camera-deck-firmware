#!/usr/bin/env sh
set -eu

cc -Wall -Wextra -Werror -std=c11 \
    -Ibsp/camera_deck \
    tests/board/test_board_pins.c \
    -o /tmp/camera_deck_board_pins_test

/tmp/camera_deck_board_pins_test

cc -Wall -Wextra -Werror -std=c11 \
    -Ibsp/camera_deck \
    tests/board/test_board_control_uart.c \
    bsp/camera_deck/board_control_uart.c \
    -o /tmp/camera_deck_board_control_uart_test

/tmp/camera_deck_board_control_uart_test

tests/board/test_board_wiring.sh
cmake -P tests/board/test_console_config.cmake

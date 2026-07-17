#!/usr/bin/env sh
set -eu

cc -Wall -Wextra -Werror -std=c11 \
    -Ibsp/camera_deck \
    tests/board/test_board_pins.c \
    -o /tmp/camera_deck_board_pins_test

/tmp/camera_deck_board_pins_test

tests/board/test_board_wiring.sh
CAMERA_DECK_ENABLE_UART2_CONSOLE=0 cmake -P tests/board/test_console_config.cmake
CAMERA_DECK_ENABLE_UART2_CONSOLE=1 cmake -P tests/board/test_console_config.cmake

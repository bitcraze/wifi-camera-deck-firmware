#!/usr/bin/env sh
set -eu

cc -Wall -Wextra -Werror -std=c11 \
    -Isrc/led \
    -Isrc/wifi \
    -Isrc/network \
    -Isrc/mjpegstreamer \
    -Isrc/camera \
    tests/led/test_led_core.c \
    src/led/led_core.c \
    -o /tmp/camera_deck_led_core_test

/tmp/camera_deck_led_core_test

tests/led/test_led_adapter_contract.sh

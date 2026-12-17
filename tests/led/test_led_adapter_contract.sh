#!/usr/bin/env sh
set -eu

file=src/led/led.c

require_text() {
    text=$1
    if ! grep -Fq "$text" "$file"; then
        echo "missing '$text' in $file" >&2
        exit 1
    fi
}

reject_text() {
    text=$1
    if grep -Fq "$text" "$file"; then
        echo "unexpected '$text' in $file" >&2
        exit 1
    fi
}

require_text "CAMERA_DECK_LED_RED_GREEN_PIN"
require_text "CAMERA_DECK_LED_ORANGE_PIN"
reject_text "CAMERA_DECK_LED_BLUE_PIN"
require_text "qcc74x_gpio_deinit(gpio, CAMERA_DECK_LED_RED_GREEN_PIN)"
reject_text "led_core_start_startup"
reject_text "led_core_advance"
require_text "led_set_system_init_result"
require_text "led_core_startup_sequence_output"
require_text "run_startup_sequence();"
require_text "led_core_get_output"
require_text "led_core_next_transition_delay_ms"
require_text "led_core_update"
require_text "wifi_get_state("
require_text "network_get_ready()"
require_text "camera_get_state()"
require_text "mjpegstreamer_get_state()"
reject_text "GPIO_PIN_3"
reject_text "GPIO_PIN_14"
reject_text "GPIO_PIN_15"
reject_text "led_pins[LED_COUNT]"

count=$(grep -c "xTaskCreate(" "$file")
if [ "$count" -ne 1 ]; then
    echo "expected one LED manager task, found $count" >&2
    exit 1
fi

#!/usr/bin/env sh
# wifi.c and wifi_api.c depend on the SDK and are not built on the host:
# check the public wifi_get_state() and the wifi.state handler in the source.
set -eu

require_text() {
    file=$1
    text=$2
    if ! grep -Fq "$text" "$file"; then
        echo "missing '$text' in $file" >&2
        exit 1
    fi
}

reject_text() {
    file=$1
    text=$2
    if grep -Fq "$text" "$file"; then
        echo "unexpected '$text' in $file" >&2
        exit 1
    fi
}

# The state enum is public, and wifi_get_state() returns it.
require_text src/wifi/wifi.h "} wifi_conn_state_t;"
reject_text src/wifi/wifi_conn.h "} wifi_conn_state_t;"
require_text src/wifi/wifi.h "int32_t wifi_get_state(wifi_conn_state_t *state);"
require_text src/wifi/wifi.c "int32_t wifi_get_state(wifi_conn_state_t *state)"
require_text src/wifi/wifi.c "*state = (wifi_conn_state_t)value;"

# wifi.state reports the enum value as u8.
require_text src/wifi/wifi_api.c "out->u8 = (uint8_t)state;"

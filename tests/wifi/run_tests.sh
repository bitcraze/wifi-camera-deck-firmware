#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."

workspace="$(mktemp -d)"
trap 'rm -rf "$workspace"' EXIT

cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Itests/wifi/fakes \
    -Isrc/wifi \
    -Isrc/network \
    -Isrc/apiservice \
    -Isrc/consoleservice \
    tests/wifi/test_wifi_scan.c \
    src/wifi/wifi_scan.c \
    src/wifi/wifi_channel.c \
    src/consoleservice/consoleservice.c \
    -o "$workspace/test_wifi_scan"

"$workspace/test_wifi_scan"

cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Itests/wifi/fakes \
    -Isrc/wifi \
    -Isrc/network \
    -Isrc/apiservice \
    -Isrc/consoleservice \
    tests/wifi/test_wifi_conn.c \
    src/wifi/wifi_conn.c \
    src/wifi/wifi_country.c \
    src/consoleservice/consoleservice.c \
    -o "$workspace/test_wifi_conn"

"$workspace/test_wifi_conn"

cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Isrc/wifi \
    tests/wifi/test_wifi_country.c \
    src/wifi/wifi_country.c \
    -o "$workspace/test_wifi_country"

"$workspace/test_wifi_country"

cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Isrc/wifi \
    tests/wifi/test_wifi_channel.c \
    src/wifi/wifi_channel.c \
    -o "$workspace/test_wifi_channel"

"$workspace/test_wifi_channel"

tests/wifi/test_wifi_state_contract.sh

#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

workspace="$(mktemp -d)"
trap 'rm -rf "$workspace"' EXIT

cc -std=c11 -Wall -Wextra -Werror \
    -Isrc/mdnsresponder \
    tests/mdns_message_test.c \
    src/mdnsresponder/mdnsmessage.c \
    -o "$workspace/mdns_message_test"

"$workspace/mdns_message_test"

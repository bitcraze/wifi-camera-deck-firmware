#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."

workspace="$(mktemp -d)"
trap 'rm -rf "$workspace"' EXIT

cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Isrc/dhcpserver \
    tests/dhcpserver/test_dhcp_message.c \
    src/dhcpserver/dhcpmessage.c \
    -o "$workspace/test_dhcp_message"

"$workspace/test_dhcp_message"

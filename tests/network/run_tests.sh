#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."

workspace="$(mktemp -d)"
trap 'rm -rf "$workspace"' EXIT

cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Isrc/network \
    tests/network/test_network_config.c \
    src/network/network_config.c \
    -o "$workspace/test_network_config"

"$workspace/test_network_config"

#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

workspace="$(mktemp -d)"
trap 'rm -rf "$workspace"' EXIT

cc -std=c11 -Wall -Wextra -Werror \
    -Itests/fakes \
    -Isrc/mjpegstreamer \
    tests/udp_registration_test.c \
    src/mjpegstreamer/udp_registration.c \
    -o "$workspace/udp_registration_test"

"$workspace/udp_registration_test"

#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

test -f Justfile
test -x scripts/fetch-sdk.sh

grep -q '^deps/$' .gitignore
just --list >/tmp/camera-deck-firmware-just-list.txt
grep -q 'init-project' /tmp/camera-deck-firmware-just-list.txt
grep -q 'fetch-sdk' /tmp/camera-deck-firmware-just-list.txt

if [ -d deps/QCCSDK-QCC74x ]; then
  test -d deps/QCCSDK-QCC74x/.git
fi

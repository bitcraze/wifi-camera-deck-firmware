#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

test -f Justfile
test -x scripts/fetch-sdk.sh

grep -q '^deps/$' .gitignore
just --list >/tmp/owl-firmware-just-list.txt
grep -q 'init-project' /tmp/owl-firmware-just-list.txt
grep -q 'fetch-sdk' /tmp/owl-firmware-just-list.txt

if [ -d deps/QCCSDK-QCC74x ]; then
  test -d deps/QCCSDK-QCC74x/.git
fi

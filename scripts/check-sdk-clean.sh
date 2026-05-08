#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

SDK_DIR="deps/QCCSDK-QCC74x"

if [ "${SDK_DEV_MODE:-}" = "1" ]; then
    echo "SDK_DEV_MODE=1: skipping SDK cleanliness check."
    exit 0
fi

if [ "${ALLOW_MODIFIED_SDK:-}" = "1" ]; then
    echo "ALLOW_MODIFIED_SDK=1: skipping SDK cleanliness check."
    exit 0
fi

if [ ! -d "$SDK_DIR/.git" ]; then
    echo "error: SDK not found at $SDK_DIR; run just fetch-sdk first" >&2
    exit 1
fi

if [ -n "$(git -C "$SDK_DIR" status --porcelain)" ]; then
    cat >&2 <<'EOF'
error: SDK checkout has local changes after applying project patches.

To discard local SDK changes and restore the expected SDK state:
  just clean-sdk

To build once with the modified SDK checkout:
  ALLOW_MODIFIED_SDK=1 just build

To work on SDK patches without normalization:
  SDK_DEV_MODE=1 just build
EOF
    exit 1
fi

echo "SDK checkout is clean."

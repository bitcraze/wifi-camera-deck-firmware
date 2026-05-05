#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

SDK_DIR="${QCCSDK_DIR:-deps/QCCSDK-QCC74x}"
PATCH_DIR="${QCCSDK_PATCH_DIR:-patches/qccsdk}"

if [ ! -d "$SDK_DIR/.git" ]; then
    echo "error: SDK not found at $SDK_DIR; run scripts/fetch-sdk.sh first" >&2
    exit 1
fi

shopt -s nullglob
patches=("$PATCH_DIR"/*.patch)

if [ ${#patches[@]} -eq 0 ]; then
    echo "No SDK patches to apply."
    exit 0
fi

for patch in "${patches[@]}"; do
    echo "Checking SDK patch: $patch"
    if git -C "$SDK_DIR" apply --check "../../$patch"; then
        git -C "$SDK_DIR" apply "../../$patch"
        echo "Applied SDK patch: $patch"
    elif git -C "$SDK_DIR" apply --reverse --check "../../$patch"; then
        echo "SDK patch already applied: $patch"
    else
        echo "error: SDK patch does not apply cleanly: $patch" >&2
        exit 1
    fi
done

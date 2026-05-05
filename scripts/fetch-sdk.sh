#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

SDK_URL="${QCCSDK_URL:-https://git.codelinaro.org/clo/qcc7xx/QCCSDK-QCC74x.git}"
SDK_REF="${QCCSDK_REF:-2.0.97}"
SDK_DIR="${QCCSDK_DIR:-deps/QCCSDK-QCC74x}"

mkdir -p "$(dirname "$SDK_DIR")"

if [ ! -d "$SDK_DIR/.git" ]; then
    echo "Cloning QCCSDK from $SDK_URL at $SDK_REF into $SDK_DIR"
    git clone --branch "$SDK_REF" --depth 1 "$SDK_URL" "$SDK_DIR"
else
    echo "QCCSDK already present in $SDK_DIR"
    current_url="$(git -C "$SDK_DIR" remote get-url origin)"
    if [ "$current_url" != "$SDK_URL" ]; then
        echo "error: SDK remote is $current_url, expected $SDK_URL" >&2
        exit 1
    fi

    git -C "$SDK_DIR" fetch --depth 1 origin tag "$SDK_REF" || git -C "$SDK_DIR" fetch --depth 1 origin "$SDK_REF"
    git -C "$SDK_DIR" checkout --detach "$SDK_REF"
fi

actual_ref="$(git -C "$SDK_DIR" describe --tags --always --dirty)"
echo "QCCSDK ready: $actual_ref"

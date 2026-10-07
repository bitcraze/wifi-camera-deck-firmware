#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

version_file="config/qccsdk_version"

if [ ! -f "$version_file" ]; then
    echo "missing $version_file" >&2
    exit 1
fi

version="$(<"$version_file")"

if [ -z "$version" ]; then
    echo "$version_file is empty" >&2
    exit 1
fi

if [ "$version" != "$(printf '%s' "$version")" ] || [[ "$version" =~ [[:space:]] ]]; then
    echo "$version_file must contain only the SDK ref, without whitespace" >&2
    exit 1
fi

if QCCSDK_REF=unexpected just --evaluate sdk_ref | grep -qx 'unexpected'; then
    echo "Justfile must not allow QCCSDK_REF to override $version_file" >&2
    exit 1
fi

if [ "$(just --evaluate sdk_ref)" != "$version" ]; then
    echo "Justfile sdk_ref does not match $version_file" >&2
    exit 1
fi

if grep -rnE 'QCCSDK_(URL|REF|DIR|PATCH_DIR)' scripts Justfile; then
    echo "SDK tooling must not use QCCSDK_* environment overrides" >&2
    exit 1
fi

if grep -rnE '2\.0\.107' scripts Justfile README.md; then
    echo "SDK version must only be stored in $version_file" >&2
    exit 1
fi

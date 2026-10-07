#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

SDK_URL="https://git.codelinaro.org/clo/qcc7xx/QCCSDK-QCC74x.git"
SDK_DIR="deps/QCCSDK-QCC74x"
SDK_REF=""
FORCE=0

while [ $# -gt 0 ]; do
    case "$1" in
        --version)
            if [ $# -lt 2 ]; then
                echo "error: --version requires an SDK ref" >&2
                exit 2
            fi
            SDK_REF="$2"
            shift 2
            ;;
        --force)
            FORCE=1
            shift
            ;;
        *)
            echo "usage: $0 --version <sdk-ref> [--force]" >&2
            exit 2
            ;;
    esac
done

if [ -z "$SDK_REF" ]; then
    echo "error: missing SDK ref; run $0 --version \"$(cat config/qccsdk_version)\"" >&2
    exit 2
fi

if [ "${SDK_DEV_MODE:-}" = "1" ]; then
    if [ ! -d "$SDK_DIR/.git" ]; then
        echo "error: SDK_DEV_MODE=1 requires an existing SDK checkout at $SDK_DIR" >&2
        exit 1
    fi
    echo "SDK_DEV_MODE=1: leaving existing SDK checkout untouched."
    exit 0
fi

mkdir -p "$(dirname "$SDK_DIR")"

if [ ! -d "$SDK_DIR/.git" ]; then
    echo "Cloning QCCSDK from $SDK_URL at $SDK_REF into $SDK_DIR"
    # SDK release tags are annotated, so git prints "warning: refs/tags/<ref>
    # ... is not a commit!" here. It is harmless: git follows the tag to its
    # commit and checks that out.
    git clone --branch "$SDK_REF" --depth 1 "$SDK_URL" "$SDK_DIR"
else
    echo "QCCSDK already present in $SDK_DIR"

    if [ -n "$(git -C "$SDK_DIR" status --porcelain)" ]; then
        if [ "${ALLOW_MODIFIED_SDK:-}" = "1" ]; then
            echo "ALLOW_MODIFIED_SDK=1: leaving modified SDK checkout untouched."
            exit 0
        fi
        if [ "$FORCE" -ne 1 ]; then
            cat >&2 <<'EOF'
error: SDK checkout has local changes.

To discard local SDK changes and restore the expected SDK state:
  just clean-sdk

To build once with the modified SDK checkout:
  ALLOW_MODIFIED_SDK=1 just build

To work on SDK patches without normalization:
  SDK_DEV_MODE=1 just build
EOF
            exit 1
        fi
    fi

    # If the requested tag, branch, or commit is already present locally, avoid
    # fetching from the network. The ^{commit} suffix ensures it resolves to a
    # commit object.
    if git -C "$SDK_DIR" rev-parse --verify --quiet "$SDK_REF^{commit}" >/dev/null; then
        echo "Using local SDK ref $SDK_REF"
    else
        current_url="$(git -C "$SDK_DIR" remote get-url origin)"
        if [ "$current_url" != "$SDK_URL" ]; then
            echo "error: SDK remote is $current_url, expected $SDK_URL" >&2
            exit 1
        fi

        echo "Fetching SDK ref $SDK_REF from $SDK_URL"
        git -C "$SDK_DIR" fetch --depth 1 origin tag "$SDK_REF" || git -C "$SDK_DIR" fetch --depth 1 origin "$SDK_REF"
    fi
fi

if [ "$FORCE" -ne 1 ] && \
   git -C "$SDK_DIR" log -1 --format=%B 2>/dev/null | grep -q '^Camera Deck SDK patch commit$' && \
   git -C "$SDK_DIR" log -1 --format=%B | grep -q "^SDK ref: $SDK_REF$"; then
    echo "SDK already at local patch commit for $SDK_REF"
    exit 0
fi

git -C "$SDK_DIR" checkout -q --force --detach "$SDK_REF" >/dev/null
git -C "$SDK_DIR" reset --hard "$SDK_REF" >/dev/null
git -C "$SDK_DIR" clean -fd >/dev/null

actual_ref="$(git -C "$SDK_DIR" describe --tags --always --dirty)"
echo "QCCSDK ready: $actual_ref"

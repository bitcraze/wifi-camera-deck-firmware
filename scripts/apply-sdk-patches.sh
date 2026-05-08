#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

SDK_DIR="deps/QCCSDK-QCC74x"
PATCH_DIR="patches/qccsdk"
SDK_REF=""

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
        *)
            echo "usage: $0 --version <sdk-ref>" >&2
            exit 2
            ;;
    esac
done

if [ -z "$SDK_REF" ]; then
    echo "error: missing SDK ref; run $0 --version \"$(cat config/qccsdk_version)\"" >&2
    exit 2
fi

if [ "${SDK_DEV_MODE:-}" = "1" ]; then
    echo "SDK_DEV_MODE=1: skipping SDK patch application."
    exit 0
fi

if [ ! -d "$SDK_DIR/.git" ]; then
    echo "error: SDK not found at $SDK_DIR; run scripts/fetch-sdk.sh first" >&2
    exit 1
fi

if [ -n "$(git -C "$SDK_DIR" status --porcelain)" ]; then
    if [ "${ALLOW_MODIFIED_SDK:-}" = "1" ]; then
        echo "ALLOW_MODIFIED_SDK=1: skipping SDK patch application on modified checkout."
        exit 0
    fi
    cat >&2 <<'EOF'
error: SDK checkout has local changes before applying project patches.

To discard local SDK changes and restore the expected SDK state:
  just clean-sdk

To build once with the modified SDK checkout:
  ALLOW_MODIFIED_SDK=1 just build

To work on SDK patches without normalization:
  SDK_DEV_MODE=1 just build
EOF
    exit 1
fi

shopt -s nullglob
patches=("$PATCH_DIR"/*.patch)

if [ ${#patches[@]} -eq 0 ]; then
    echo "No SDK patches to apply."
    exit 0
fi

patchset_hash="$(sha256sum "${patches[@]}" | sha256sum | cut -d ' ' -f1)"
project_commit="$(git rev-parse --verify HEAD)"
expected_subject="Camera Deck SDK patch commit"

if git -C "$SDK_DIR" log -1 --format=%B | grep -q "^$expected_subject$" && \
   git -C "$SDK_DIR" log -1 --format=%B | grep -q "^Project commit: $project_commit$" && \
   git -C "$SDK_DIR" log -1 --format=%B | grep -q "^SDK ref: $SDK_REF$" && \
   git -C "$SDK_DIR" log -1 --format=%B | grep -q "^Patchset hash: $patchset_hash$"; then
    echo "SDK patches already applied for patchset $patchset_hash."
    exit 0
fi

if ! git -C "$SDK_DIR" rev-parse --verify --quiet "$SDK_REF^{commit}" >/dev/null; then
    echo "error: SDK ref $SDK_REF is not available locally; run scripts/fetch-sdk.sh first" >&2
    exit 1
fi

git -C "$SDK_DIR" checkout -q --force --detach "$SDK_REF" >/dev/null
git -C "$SDK_DIR" reset --hard "$SDK_REF" >/dev/null
git -C "$SDK_DIR" clean -fd >/dev/null

for patch in "${patches[@]}"; do
    echo "Checking SDK patch: $patch"
    if git -C "$SDK_DIR" apply --check "../../$patch"; then
        git -C "$SDK_DIR" apply "../../$patch"
        echo "Applied SDK patch: $patch"
    else
        echo "error: SDK patch does not apply cleanly: $patch" >&2
        exit 1
    fi
done

if [ -z "$(git -C "$SDK_DIR" status --porcelain)" ]; then
    echo "SDK patches produced no changes."
    exit 0
fi

git -C "$SDK_DIR" add -A
git -C "$SDK_DIR" \
    -c user.name="Camera Deck SDK tooling" \
    -c user.email="camera-deck-sdk-tooling@example.invalid" \
    commit -q \
    -m "$expected_subject" \
    -m "Project commit: $project_commit" \
    -m "SDK ref: $SDK_REF" \
    -m "Patchset hash: $patchset_hash"

echo "SDK patches committed locally: $(git -C "$SDK_DIR" rev-parse --short HEAD)"

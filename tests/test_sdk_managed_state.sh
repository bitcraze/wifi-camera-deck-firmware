#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "$0")/.." && pwd)"
workspace="$(mktemp -d)"
trap 'rm -rf "$workspace"' EXIT

project="$workspace/project"
sdk_dir="$project/deps/QCCSDK-QCC74x"
patch_dir="$project/patches/qccsdk"

mkdir -p "$project" "$patch_dir" "$(dirname "$sdk_dir")"
cp -R "$repo_root/scripts" "$project/scripts"
mkdir -p "$project/config"
printf 'test-ref\n' > "$project/config/qccsdk_version"

git init -q "$project"
git -C "$project" config user.email test@example.com
git -C "$project" config user.name 'Test User'

git init -q "$sdk_dir"
git -C "$sdk_dir" config user.email test@example.com
git -C "$sdk_dir" config user.name 'Test User'
printf 'base\n' > "$sdk_dir/sensor.txt"
git -C "$sdk_dir" add sensor.txt
git -C "$sdk_dir" commit -q -m 'upstream sdk'
git -C "$sdk_dir" tag test-ref
printf 'patched\n' > "$sdk_dir/sensor.txt"
git -C "$sdk_dir" diff > "$patch_dir/0001-test.patch"
git -C "$sdk_dir" checkout -q -- sensor.txt

git -C "$project" add scripts config patches
git -C "$project" commit -q -m 'test project'

cd "$project"

scripts/fetch-sdk.sh --version test-ref
scripts/apply-sdk-patches.sh --version test-ref

if [ "$(git -C "$sdk_dir" status --porcelain)" != "" ]; then
    echo "SDK must be clean after managed patch application" >&2
    git -C "$sdk_dir" status --short >&2
    exit 1
fi

if [ "$(<"$sdk_dir/sensor.txt")" != "patched" ]; then
    echo "SDK patch was not applied" >&2
    exit 1
fi

if ! git -C "$sdk_dir" log -1 --format=%B | grep -q 'Camera Deck SDK patch commit'; then
    echo "SDK patch application must create a local patch commit" >&2
    exit 1
fi

first_patch_commit="$(git -C "$sdk_dir" rev-parse HEAD)"
scripts/fetch-sdk.sh --version test-ref >"$workspace/refetch.out" 2>&1
scripts/apply-sdk-patches.sh --version test-ref
second_patch_commit="$(git -C "$sdk_dir" rev-parse HEAD)"

if grep -q 'leaving .* commit behind' "$workspace/refetch.out"; then
    echo "managed SDK preparation must not abandon a matching local patch commit" >&2
    cat "$workspace/refetch.out" >&2
    exit 1
fi

if [ "$second_patch_commit" != "$first_patch_commit" ]; then
    echo "managed SDK preparation must reuse a matching local patch commit" >&2
    exit 1
fi

perl -0pi -e 's/\+patched/\+patched-v2/' "$patch_dir/0001-test.patch"
git -C "$project" add patches/qccsdk/0001-test.patch
git -C "$project" commit -q -m 'update patchset'
scripts/fetch-sdk.sh --version test-ref
scripts/apply-sdk-patches.sh --version test-ref

if [ "$(<"$sdk_dir/sensor.txt")" != "patched-v2" ]; then
    echo "managed SDK preparation must regenerate the local patch commit when the patchset changes" >&2
    exit 1
fi

printf 'local edit\n' >> "$sdk_dir/sensor.txt"

if scripts/fetch-sdk.sh --version test-ref >"$workspace/dirty.out" 2>&1; then
    echo "fetch-sdk must fail on a modified SDK checkout" >&2
    exit 1
fi

if ! grep -q 'just clean-sdk' "$workspace/dirty.out" || ! grep -q 'ALLOW_MODIFIED_SDK=1 just build' "$workspace/dirty.out"; then
    echo "dirty SDK failure must explain clean and bypass actions" >&2
    cat "$workspace/dirty.out" >&2
    exit 1
fi

SDK_DEV_MODE=1 scripts/fetch-sdk.sh --version test-ref
SDK_DEV_MODE=1 scripts/apply-sdk-patches.sh --version test-ref

if [ "$(tail -n 1 "$sdk_dir/sensor.txt")" != "local edit" ]; then
    echo "SDK_DEV_MODE must leave local SDK edits untouched" >&2
    exit 1
fi

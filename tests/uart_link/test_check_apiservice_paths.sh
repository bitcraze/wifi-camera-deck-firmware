#!/usr/bin/env sh
# scripts/check-apiservice-paths.sh must pass a valid set of paths and fail a path
# with bad syntax and a duplicate path. It is run against host-compiled object
# files, which have the same section names as the firmware.
set -eu

script=scripts/check-apiservice-paths.sh
# sizeof(apiservice_entry_t) on the host: six pointer-sized fields.
entry_size=$(( $(getconf LONG_BIT) / 8 * 6 ))
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# compile <name> <registration lines>
compile() {
    {
        echo '#include "apiservice.h"'
        echo 'static uint8_t s_a __attribute__((unused)), s_b __attribute__((unused));'
        echo "$2"
    } > "$work/$1.c"
    cc -Wall -Wextra -Werror -std=c11 -Isrc/apiservice -c "$work/$1.c" -o "$work/$1.o"
}

expect_pass() {
    if ! "$script" readelf "$entry_size" "$@" > "$work/out" 2>&1; then
        echo "check-apiservice-paths.sh failed on valid paths:" >&2
        cat "$work/out" >&2
        exit 1
    fi
}

# expect_fail <text that the output must have> <file>...
expect_fail() {
    expected="$1"
    shift
    if "$script" readelf "$entry_size" "$@" > "$work/out" 2>&1; then
        echo "check-apiservice-paths.sh passed, expected: $expected" >&2
        exit 1
    fi
    if ! grep -q -F "$expected" "$work/out"; then
        echo "check-apiservice-paths.sh output lacks: $expected" >&2
        cat "$work/out" >&2
        exit 1
    fi
}

compile valid 'APISERVICE_VAR("stream.mjpeg_quality", s_a, R);
APISERVICE_RANGE("stream.max_mjpeg_quality", s_b, 10, 100);
APISERVICE_DEBUG(s_a);
APISERVICE_VAR("A.B_c.9d", s_b, RW);'
compile valid_other 'APISERVICE_VAR("stream.other", s_a, RW);
APISERVICE_VAR("single", s_b, RW);'
compile none 'uint8_t apiservice_paths_test_unused(void) { return (uint8_t)(s_a + s_b); }'

compile bad_double_dot 'APISERVICE_VAR("stream..quality", s_a, RW); APISERVICE_VAR("ok.path", s_b, RW);'
compile bad_char 'APISERVICE_VAR("stream.mjpeg-quality", s_a, RW); APISERVICE_VAR("ok.path", s_b, RW);'
compile bad_trailing_dot 'APISERVICE_VAR("stream.quality.", s_a, RW); APISERVICE_VAR("ok.path", s_b, RW);'
compile bad_leading_underscore 'APISERVICE_VAR("stream._quality", s_a, RW); APISERVICE_VAR("ok.path", s_b, RW);'

compile duplicate_other_file 'APISERVICE_VAR("stream.mjpeg_quality", s_b, RW);'
compile duplicate_same_file 'APISERVICE_VAR("stream.twice", s_a, RW);
APISERVICE_VAR("stream.once", s_a, RW);
APISERVICE_VAR("stream.twice", s_b, RW);'
compile duplicate_every_section 'APISERVICE_VAR("stream.twice", s_a, RW);
APISERVICE_VAR("stream.twice", s_b, RW);
APISERVICE_VAR("stream.also_twice", s_a, RW);
APISERVICE_VAR("stream.also_twice", s_b, RW);'

expect_pass "$work/valid.o"
expect_pass "$work/valid.o" "$work/valid_other.o"
expect_pass "$work/none.o"

expect_fail "API Service path 'stream..quality' has bad syntax" "$work/bad_double_dot.o"
expect_fail "API Service path 'stream.mjpeg-quality' has bad syntax" "$work/bad_char.o"
expect_fail "API Service path 'stream.quality.' has bad syntax" "$work/bad_trailing_dot.o"
expect_fail "API Service path 'stream._quality' has bad syntax" "$work/bad_leading_underscore.o"
expect_fail "API Service path 'stream..quality' has bad syntax" "$work/valid.o" "$work/bad_double_dot.o"

expect_fail "API Service path 'stream.mjpeg_quality' is registered more than once" \
    "$work/valid.o" "$work/duplicate_other_file.o"
expect_fail "API Service path 'stream.twice' is registered more than once" \
    "$work/duplicate_same_file.o"
expect_fail "API Service path 'stream.twice' is registered more than once" \
    "$work/duplicate_every_section.o"
expect_fail "API Service path 'stream.also_twice' is registered more than once" \
    "$work/duplicate_every_section.o"

# A wrong entry size fails instead of hiding duplicates.
entry_size=$((entry_size + 4))
expect_fail "which is not a multiple of the entry size $entry_size" "$work/valid.o"
entry_size=$((entry_size - 4))

# The firmware build passes a static library.
ar rcs "$work/libvalid.a" "$work/valid.o" "$work/valid_other.o" "$work/none.o"
expect_pass "$work/libvalid.a"
ar rcs "$work/libduplicate.a" "$work/valid.o" "$work/duplicate_other_file.o"
expect_fail "API Service path 'stream.mjpeg_quality' is registered more than once" \
    "$work/libduplicate.a"

# The firmware build also passes the object file of main.c, which is not part
# of the static library.
ar rcs "$work/libapp.a" "$work/valid.o" "$work/none.o"
expect_pass "$work/libapp.a" "$work/valid_other.o"
expect_fail "API Service path 'stream.mjpeg_quality' is registered more than once" \
    "$work/libapp.a" "$work/duplicate_other_file.o"
expect_fail "API Service path 'stream..quality' has bad syntax" \
    "$work/libapp.a" "$work/bad_double_dot.o"

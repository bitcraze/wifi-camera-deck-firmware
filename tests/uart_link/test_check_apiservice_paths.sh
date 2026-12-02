#!/usr/bin/env sh
# scripts/check-apiservice-paths.sh must pass a valid set of paths and fail a path
# with bad syntax and a duplicate path, of a state or of a command. A path that
# is both a state and a command is valid. A contract must have a valid
# namespace and ID, and a namespace may only be declared once. It is run against host-compiled
# object files, which have the same section names as the firmware.
set -eu

script=scripts/check-apiservice-paths.sh
# sizeof(apiservice_state_entry_t) on the host: six pointer-sized fields, and
# sizeof(apiservice_cmd_entry_t): four pointer-sized fields, and
# sizeof(apiservice_contract_entry_t): five pointer-sized fields.
entry_size=$(( $(getconf LONG_BIT) / 8 * 6 ))
cmd_entry_size=$(( $(getconf LONG_BIT) / 8 * 4 ))
contract_entry_size=$(( $(getconf LONG_BIT) / 8 * 5 ))
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# compile <name> <registration lines>
compile() {
    {
        echo '#include "apiservice.h"'
        echo 'static uint8_t s_a __attribute__((unused)), s_b __attribute__((unused));'
        echo 'static __attribute__((unused)) uint8_t cmd(const apiservice_value_t *a, apiservice_value_t *o) { (void)a; (void)o; return 0; }'
        echo "$2"
    } > "$work/$1.c"
    cc -Wall -Wextra -Werror -std=c11 -Isrc/apiservice -c "$work/$1.c" -o "$work/$1.o"
}

expect_pass() {
    if ! "$script" readelf "$entry_size" "$cmd_entry_size" "$contract_entry_size" "$@" > "$work/out" 2>&1; then
        echo "check-apiservice-paths.sh failed on valid paths:" >&2
        cat "$work/out" >&2
        exit 1
    fi
}

# expect_fail <text that the output must have> <file>...
expect_fail() {
    expected="$1"
    shift
    if "$script" readelf "$entry_size" "$cmd_entry_size" "$contract_entry_size" "$@" > "$work/out" 2>&1; then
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
APISERVICE_VAR("A.B_c.9d", s_b, RW);
APISERVICE_CMD("camera.capture", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'
compile valid_other 'APISERVICE_VAR("stream.other", s_a, RW);
APISERVICE_VAR("single", s_b, RW);
APISERVICE_CMD("camera.snapshot", APISERVICE_VALUE_TYPE_U16, APISERVICE_VALUE_TYPE_U32, cmd);'
compile none 'uint8_t apiservice_paths_test_unused(void) { return (uint8_t)(s_a + s_b); }'
# A path that is a state in one file and a command in another, or both in
# one file, is valid.
compile both_other_file 'APISERVICE_CMD("stream.mjpeg_quality", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'
compile both_same_file 'APISERVICE_VAR("stream.reset", s_a, RW);
APISERVICE_CMD("stream.reset", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'
compile cmd_only 'APISERVICE_CMD("camera.capture2", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'

compile bad_double_dot 'APISERVICE_VAR("stream..quality", s_a, RW); APISERVICE_VAR("ok.path", s_b, RW);'
compile bad_char 'APISERVICE_VAR("stream.mjpeg-quality", s_a, RW); APISERVICE_VAR("ok.path", s_b, RW);'
compile bad_trailing_dot 'APISERVICE_VAR("stream.quality.", s_a, RW); APISERVICE_VAR("ok.path", s_b, RW);'
compile bad_leading_underscore 'APISERVICE_VAR("stream._quality", s_a, RW); APISERVICE_VAR("ok.path", s_b, RW);'

compile duplicate_other_file 'APISERVICE_VAR("stream.mjpeg_quality", s_b, RW);'
compile duplicate_same_file 'APISERVICE_VAR("stream.twice", s_a, RW);
APISERVICE_VAR("stream.once", s_a, RW);
APISERVICE_VAR("stream.twice", s_b, RW);'
compile cmd_bad_syntax 'APISERVICE_CMD("camera..capture", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'
compile cmd_duplicate_other_file 'APISERVICE_CMD("camera.capture", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'
compile cmd_duplicate_same_file 'APISERVICE_CMD("camera.twice", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);
APISERVICE_CMD("camera.twice", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'
compile contracts 'APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 0, 1, APISERVICE_TRUSTED_WRITE);
APISERVICE_CONTRACT("Cam_2", "x", 1, 0, 0);'
compile contract_other_file 'APISERVICE_CONTRACT("network", "bitcraze.network", 0, 1, APISERVICE_TRUSTED_WRITE);'
compile contract_bad_ns 'APISERVICE_CONTRACT("wi.fi", "bitcraze.wifi", 0, 1, 0);'
compile contract_bad_ns_char 'APISERVICE_CONTRACT("wi-fi", "bitcraze.wifi", 0, 1, 0);'
compile contract_bad_id 'APISERVICE_CONTRACT("wifi", "bitcraze..wifi", 0, 1, 0);'
compile contract_duplicate_other_file 'APISERVICE_CONTRACT("wifi", "other.wifi", 0, 1, 0);'
compile contract_duplicate_same_file 'APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 0, 1, 0);
APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 0, 2, 0);'
compile duplicate_every_section 'APISERVICE_VAR("stream.twice", s_a, RW);
APISERVICE_VAR("stream.twice", s_b, RW);
APISERVICE_VAR("stream.also_twice", s_a, RW);
APISERVICE_VAR("stream.also_twice", s_b, RW);'

expect_pass "$work/valid.o"
expect_pass "$work/valid.o" "$work/valid_other.o"
expect_pass "$work/none.o"
expect_pass "$work/valid.o" "$work/both_other_file.o"
expect_pass "$work/both_same_file.o"
expect_pass "$work/cmd_only.o"

# expect_output <text that the output of the last run must have>
expect_output() {
    if ! grep -q -F "$1" "$work/out"; then
        echo "check-apiservice-paths.sh output lacks: $1" >&2
        cat "$work/out" >&2
        exit 1
    fi
}

expect_pass "$work/valid.o"
expect_output "4 states, 1 commands and 0 contracts registered, all valid and unique"
expect_pass "$work/cmd_only.o"
expect_output "0 states, 1 commands and 0 contracts registered, all valid and unique"
expect_pass "$work/contracts.o" "$work/contract_other_file.o"
expect_output "0 states, 0 commands and 3 contracts registered, all valid and unique"
expect_pass "$work/none.o"
expect_output "none registered"

expect_fail "API Service state path 'stream..quality' has bad syntax" "$work/bad_double_dot.o"
expect_fail "API Service state path 'stream.mjpeg-quality' has bad syntax" "$work/bad_char.o"
expect_fail "API Service state path 'stream.quality.' has bad syntax" "$work/bad_trailing_dot.o"
expect_fail "API Service state path 'stream._quality' has bad syntax" "$work/bad_leading_underscore.o"
expect_fail "API Service state path 'stream..quality' has bad syntax" "$work/valid.o" "$work/bad_double_dot.o"

expect_fail "API Service state path 'stream.mjpeg_quality' is registered more than once" \
    "$work/valid.o" "$work/duplicate_other_file.o"
expect_fail "API Service state path 'stream.twice' is registered more than once" \
    "$work/duplicate_same_file.o"
expect_fail "API Service state path 'stream.twice' is registered more than once" \
    "$work/duplicate_every_section.o"
expect_fail "API Service state path 'stream.also_twice' is registered more than once" \
    "$work/duplicate_every_section.o"

expect_fail "API Service command path 'camera..capture' has bad syntax" "$work/cmd_bad_syntax.o"
expect_fail "API Service command path 'camera.capture' is registered more than once" \
    "$work/valid.o" "$work/cmd_duplicate_other_file.o"
expect_fail "API Service command path 'camera.twice' is registered more than once" \
    "$work/cmd_duplicate_same_file.o"

expect_fail "API Service contract 'wi.fi/bitcraze.wifi' has a bad namespace or ID" "$work/contract_bad_ns.o"
expect_fail "API Service contract 'wi-fi/bitcraze.wifi' has a bad namespace or ID" "$work/contract_bad_ns_char.o"
expect_fail "API Service contract 'wifi/bitcraze..wifi' has a bad namespace or ID" "$work/contract_bad_id.o"
expect_fail "API Service contract namespace 'wifi' is declared more than once" \
    "$work/contracts.o" "$work/contract_duplicate_other_file.o"
expect_fail "API Service contract namespace 'wifi' is declared more than once" \
    "$work/contract_duplicate_same_file.o"

# A wrong entry size fails instead of hiding duplicates.
entry_size=$((entry_size + 4))
expect_fail "which is not a multiple of the entry size $entry_size" "$work/valid.o"
entry_size=$((entry_size - 4))
cmd_entry_size=$((cmd_entry_size + 4))
expect_fail "API Service command path 'camera.capture' has a section of" "$work/valid.o"
cmd_entry_size=$((cmd_entry_size - 4))
contract_entry_size=$((contract_entry_size + 4))
expect_fail "API Service contract 'wifi/bitcraze.wifi' has a section of" "$work/contracts.o"
contract_entry_size=$((contract_entry_size - 4))

# The firmware build passes a static library.
ar rcs "$work/libvalid.a" "$work/valid.o" "$work/valid_other.o" "$work/none.o"
expect_pass "$work/libvalid.a"
ar rcs "$work/libduplicate.a" "$work/valid.o" "$work/duplicate_other_file.o"
expect_fail "API Service state path 'stream.mjpeg_quality' is registered more than once" \
    "$work/libduplicate.a"

# The firmware build also passes the object file of main.c, which is not part
# of the static library.
ar rcs "$work/libapp.a" "$work/valid.o" "$work/none.o"
expect_pass "$work/libapp.a" "$work/valid_other.o"
expect_fail "API Service state path 'stream.mjpeg_quality' is registered more than once" \
    "$work/libapp.a" "$work/duplicate_other_file.o"
expect_fail "API Service state path 'stream..quality' has bad syntax" \
    "$work/libapp.a" "$work/bad_double_dot.o"

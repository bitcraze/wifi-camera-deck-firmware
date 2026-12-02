#!/usr/bin/env sh
# Misuse of the registration macros must fail to compile, and correct use
# must compile. Each case is one file with one registration.
set -eu

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# compile <name> <declarations and registration>
compile() {
    {
        echo '#include "apiservice.h"'
        echo "$2"
    } > "$work/$1.c"
    cc -Wall -Wextra -Werror -std=c11 -Isrc/apiservice -c "$work/$1.c" \
        -o "$work/$1.o" > "$work/$1.out" 2>&1
}

expect_compiles() {
    if ! compile "$1" "$2"; then
        echo "$1: failed to compile, expected success:" >&2
        cat "$work/$1.out" >&2
        exit 1
    fi
}

# expect_error <name> <text that the compiler output must have> <code>
expect_error() {
    if compile "$1" "$3"; then
        echo "$1: compiled, expected an error" >&2
        exit 1
    fi
    if ! grep -q -F "$2" "$work/$1.out"; then
        echo "$1: compiler output lacks: $2" >&2
        cat "$work/$1.out" >&2
        exit 1
    fi
}

expect_compiles valid '
static uint64_t s_u64;
static int64_t s_i64;
static char s_str[256];
static char s_str_small[1];
static uint8_t s_bytes[255];
static uint8_t s_bytes_len;
APISERVICE_VAR("a.u64", s_u64, RW);
APISERVICE_RANGE("a.i64", s_i64, INT64_MIN, INT64_MAX);
APISERVICE_DEBUG(s_i64);
APISERVICE_STRING("a.str", s_str, RW);
APISERVICE_STRING("a.str_small", s_str_small, R);
APISERVICE_BYTES("a.bytes", s_bytes, s_bytes_len, W);
static uint8_t cmd(const apiservice_value_t *arg, apiservice_value_t *out)
{ (void)arg; (void)out; return 0; }
APISERVICE_CMD("a.cmd", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);
APISERVICE_CMD("a.cmd_value", APISERVICE_VALUE_TYPE_U16,
               APISERVICE_VALUE_TYPE_BYTES, cmd);
APISERVICE_CMD("a.u64", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'

# u64 has no range functions.
expect_error range_u64 "uint64_t" '
static uint64_t s_u64;
APISERVICE_RANGE("a.u64", s_u64, 0, 10);'

expect_error string_pointer "needs a char array" '
static char s_buf[8];
static char *s_ptr = s_buf;
APISERVICE_STRING("a.str", s_ptr, RW);'

expect_error string_uint8 "needs a char array" '
static uint8_t s_buf[8];
APISERVICE_STRING("a.str", s_buf, RW);'

expect_error string_const "needs a char array" '
static const char s_buf[8] = "abc";
APISERVICE_STRING("a.str", s_buf, R);'

expect_error string_too_large "larger than 256 bytes" '
static char s_buf[257];
APISERVICE_STRING("a.str", s_buf, RW);'

expect_error string_access "APISERVICE_GET_IF_RO" '
static char s_buf[8];
APISERVICE_STRING("a.str", s_buf, RO);'

expect_error bytes_pointer "needs a uint8_t array" '
static uint8_t s_buf[8];
static uint8_t *s_ptr = s_buf;
static uint8_t s_len;
APISERVICE_BYTES("a.bytes", s_ptr, s_len, RW);'

expect_error bytes_char "needs a uint8_t array" '
static char s_buf[8];
static uint8_t s_len;
APISERVICE_BYTES("a.bytes", s_buf, s_len, RW);'

expect_error bytes_too_large "larger than 255 bytes" '
static uint8_t s_buf[256];
static uint8_t s_len;
APISERVICE_BYTES("a.bytes", s_buf, s_len, RW);'

expect_error bytes_len_type "length variable is not a uint8_t" '
static uint8_t s_buf[8];
static uint16_t s_len;
APISERVICE_BYTES("a.bytes", s_buf, s_len, RW);'

expect_error bytes_len_const "length variable is not a uint8_t" '
static uint8_t s_buf[8];
static const uint8_t s_len = 0;
APISERVICE_BYTES("a.bytes", s_buf, s_len, R);'

# A command function must be a function that matches apiservice_cmd_fn_t.
expect_error cmd_signature "not a function of type apiservice_cmd_fn_t" '
static uint8_t cmd(const apiservice_value_t *arg)
{ (void)arg; return 0; }
APISERVICE_CMD("a.cmd", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'

expect_error cmd_type_misspelled "APISERVICE_VALUE_TYPE_U17" '
static uint8_t cmd(const apiservice_value_t *arg, apiservice_value_t *out)
{ (void)arg; (void)out; return 0; }
APISERVICE_CMD("a.cmd", APISERVICE_VALUE_TYPE_U17, APISERVICE_CMD_NONE, cmd);'

expect_error cmd_empty_path "API Service path is empty" '
static uint8_t cmd(const apiservice_value_t *arg, apiservice_value_t *out)
{ (void)arg; (void)out; return 0; }
APISERVICE_CMD("", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, cmd);'

expect_error cmd_null "not a function of type apiservice_cmd_fn_t" '
APISERVICE_CMD("a.cmd", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, NULL);'

expect_error cmd_function_pointer "not a function of type apiservice_cmd_fn_t" '
static uint8_t cmd(const apiservice_value_t *arg, apiservice_value_t *out)
{ (void)arg; (void)out; return 0; }
static apiservice_cmd_fn_t const s_fn = cmd;
APISERVICE_CMD("a.cmd", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE, s_fn);'

expect_compiles contract_valid '
APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 0, 1, APISERVICE_TRUSTED_WRITE);
APISERVICE_CONTRACT("camera", "bitcraze.camera", 255, 255, 0);'

expect_error contract_empty_namespace "API Service contract namespace is empty" '
APISERVICE_CONTRACT("", "bitcraze.wifi", 0, 1, 0);'

expect_error contract_empty_id "API Service contract ID is empty" '
APISERVICE_CONTRACT("wifi", "", 0, 1, 0);'

# 85 bytes: 4 of header, then 1 + 13 + 1 + 63 + 3 = 81 fit, one more does not.
expect_compiles contract_longest '
APISERVICE_CONTRACT("abcdefghijklm", "a23456789.123456789.123456789.123456789.123456789.123456789.123", 0, 1, 0);'

expect_error contract_too_long "API Service contract entry does not fit one response" '
APISERVICE_CONTRACT("abcdefghijklmn", "a23456789.123456789.123456789.123456789.123456789.123456789.123", 0, 1, 0);'

expect_error contract_version "API Service contract version is not two u8" '
APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 256, 1, 0);'

expect_error contract_reserved_flag "API Service contract flags have a reserved bit set" '
APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 0, 1, 0x02u);'

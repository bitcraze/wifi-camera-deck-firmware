#pragma once

#include "apiservice.h"

/* Test paths of the API Service host tests. The variables and functions
 * here back both the hand-written entry tables below and the registrations in
 * test_apiservice_macros.c. */

extern uint8_t apiservice_test_u8_rw;
extern uint8_t apiservice_test_u8_r;
extern uint8_t apiservice_test_u8_w;
extern bool apiservice_test_bool_rw;
extern int32_t apiservice_test_i32_rw;
extern uint8_t apiservice_test_u8_range;
extern int16_t apiservice_test_i16_range;
extern uint8_t dbg_var;
extern uint64_t apiservice_test_u64_rw;
extern int64_t apiservice_test_i64_range;
extern char apiservice_test_string_rw[8];
extern uint8_t apiservice_test_bytes_rw[4];
extern uint8_t apiservice_test_bytes_rw_len;
/* Backing state of test.u8_notify, whose set function also stores the value
 * in test.u8_r and notifies test.u8_r. */
extern uint8_t apiservice_test_u8_notify;

/* Backing state of test.u64_fn. */
extern uint64_t apiservice_test_u64;
/* Length of the string that test.string_fn returns. */
extern uint8_t apiservice_test_string_len;
/* Set the string that test.string_fn and test.cmd_string return. */
void apiservice_test_set_string(const uint8_t *data, uint8_t len);
/* Error code that the functions of test.error_fn return. 0 is success. */
extern uint8_t apiservice_test_error_code;
/* Value of test.error_fn, and how often its functions were called. */
extern uint8_t apiservice_test_error_value;
extern unsigned int apiservice_test_error_get_calls;
extern unsigned int apiservice_test_error_set_calls;
/* Detail that the functions of test.error_fn give with
 * apiservice_error_detail(), whatever they return. NULL gives none. */
extern const char *apiservice_test_error_detail;

extern const apiservice_range_t apiservice_test_u8_range_ctx;
extern const apiservice_range_t apiservice_test_i16_range_ctx;
extern const apiservice_range_t apiservice_test_i64_range_ctx;
extern const apiservice_buffer_t apiservice_test_string_rw_ctx;
extern const apiservice_buffer_t apiservice_test_bytes_rw_ctx;

uint8_t apiservice_test_get_u64(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_test_set_u64(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_test_get_string(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_test_get_error(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_test_set_error(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_test_get_notify(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_test_set_notify(void *ctx, const apiservice_value_t *in);

/* Commands. Every command function counts the call, records whether arg and
 * out were NULL and the type of out, and gives apiservice_test_error_detail
 * and returns apiservice_test_error_code like the functions of
 * test.error_fn. On success:
 * - test.cmd_none (none, none) does nothing else.
 * - test.cmd_u16 (u16, none) stores the argument in apiservice_test_cmd_value.
 * - test.cmd_u32 (none, u32) returns apiservice_test_cmd_value.
 * - test.cmd_u16_u32 (u16, u32) returns twice the argument.
 * - test.cmd_echo (bytes, bytes) returns the argument.
 * - test.cmd_string (none, string) returns the string of test.string_fn.
 * - test.u8_r (none, u8), also a state, adds one to the state, notifies it
 *   and returns the new value. */
extern unsigned int apiservice_test_cmd_calls;
extern bool apiservice_test_cmd_arg_null;
extern bool apiservice_test_cmd_out_null;
extern uint8_t apiservice_test_cmd_out_type;
extern uint32_t apiservice_test_cmd_value;

uint8_t apiservice_test_cmd_none(const apiservice_value_t *arg,
                                 apiservice_value_t *out);
uint8_t apiservice_test_cmd_u16(const apiservice_value_t *arg,
                                apiservice_value_t *out);
uint8_t apiservice_test_cmd_u32(const apiservice_value_t *arg,
                                apiservice_value_t *out);
uint8_t apiservice_test_cmd_u16_u32(const apiservice_value_t *arg,
                                    apiservice_value_t *out);
uint8_t apiservice_test_cmd_echo(const apiservice_value_t *arg,
                                 apiservice_value_t *out);
uint8_t apiservice_test_cmd_string(const apiservice_value_t *arg,
                                   apiservice_value_t *out);
uint8_t apiservice_test_cmd_u8_r(const apiservice_value_t *arg,
                                 apiservice_value_t *out);

extern const apiservice_state_entry_t apiservice_test_table[];
extern const size_t apiservice_test_table_count;
extern const apiservice_cmd_entry_t apiservice_test_cmd_table[];
extern const size_t apiservice_test_cmd_table_count;
/* Contracts: debug is test.debug 2.0, test is bitcraze.test 0.1,
 * trusted-write. */
extern const apiservice_contract_entry_t apiservice_test_contract_table[];
extern const size_t apiservice_test_contract_table_count;

/* Set every variable above to its start value. */
void apiservice_test_reset(void);
/* Reset the variables and give the hand-written tables to the registry. */
void apiservice_test_use_table(void);

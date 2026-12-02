/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "apiservice_entry.h"
#include "apiservice_protocol.h"
#include "apiservice_value.h"

#define APISERVICE_CONTRACT_ID "bitcraze.api"
#define APISERVICE_CONTRACT_ID_LEN (sizeof(APISERVICE_CONTRACT_ID) - 1u)
#define APISERVICE_VERSION_MAJOR 0u
#define APISERVICE_VERSION_MINOR 0u
#define APISERVICE_RX_CREDIT 1u

/* Size of the request buffer and of the response buffer of the API Service task.
 * A request or a response is at most one Link unit, and the deck never
 * negotiates a payload larger than this. */
#define APISERVICE_MAX_MESSAGE_BYTES 85u

/* Registration macros. Use one of these at file scope to register a state
 * or a command. */

/* Get and set functions written for this state. Pass NULL for a function
 * that the state does not have. */
#define APISERVICE_STATE_FN(path_, type_, get, set)                               \
    APISERVICE_STATE_ENTRY(path_, type_, get, set, NULL)

/* A plain variable. access is R, W or RW. A 64-bit variable is copied
 * inside a critical section, and its owner accesses it only inside one. */
#define APISERVICE_VAR(path_, var_, access_)                                      \
    APISERVICE_STATE_ENTRY(path_, APISERVICE_TYPE_OF(var_),                       \
        APISERVICE_GET_IF_##access_(APISERVICE_VAR_GET_FN_OF(var_)),              \
        APISERVICE_SET_IF_##access_(APISERVICE_VAR_SET_FN_OF(var_)),              \
        &(var_))

/* A variable with a range check on SET. The path is read-write. Not for a
 * uint64_t variable. */
#define APISERVICE_RANGE(path_, var_, min_, max_)                                 \
    APISERVICE_RANGE_(path_, var_, min_, max_, __COUNTER__)

/* A char array that holds a NUL-terminated string, 1 to 256 bytes.
 * access is R, W or RW. The owner accesses the array only inside a critical
 * section. */
#define APISERVICE_STRING(path_, buf_, access_)                                   \
    APISERVICE_STRING_(path_, buf_, access_, __COUNTER__)

/* A uint8_t array, 1 to 255 bytes, and a uint8_t variable that holds the
 * number of bytes in use. access is R, W or RW. The owner accesses both only
 * inside a critical section, and changes both in the same one. */
#define APISERVICE_BYTES(path_, buf_, len_, access_)                              \
    APISERVICE_BYTES_(path_, buf_, len_, access_, __COUNTER__)

/* A variable for development, read-write, under the path debug.<var>. */
#define APISERVICE_DEBUG(var_) APISERVICE_VAR("debug." #var_, var_, RW)

/* Bit 0 of the flags of a contract: the contract is trusted-write. The
 * Crazyflie refuses SET and CMD under its namespace unless the request comes
 * over a trusted link (USB). The deck itself does not check: it trusts
 * every request that it receives. Bits 1 to 7 are reserved. */
#define APISERVICE_TRUSTED_WRITE 0x01u

/* Declare that the paths under the namespace ns_ implement the contract id_,
 * version major_.minor_. One per contract, at file scope in the file of its
 * paths, e.g.
 *   APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 0, 1, APISERVICE_TRUSTED_WRITE);
 * ns_ is one path segment and id_ a contract ID ("bitcraze.wifi"). flags_ is
 * 0 or APISERVICE_TRUSTED_WRITE. A path under no contract is open over any
 * link. */
#define APISERVICE_CONTRACT(ns_, id_, major_, minor_, flags_)                     \
    APISERVICE_CONTRACT_ENTRY(ns_, id_, major_, minor_, flags_)

/* A command function, invoked with CMD. arg_type is the value type code of
 * the argument and result_type the value type code of the result, written as
 * the full constant, e.g. APISERVICE_VALUE_TYPE_U16. Pass APISERVICE_CMD_NONE
 * for a command without an argument, or for a command that answers OK. fn is
 * a function of type apiservice_cmd_fn_t, named directly; NULL or a function
 * pointer variable does not compile. */
#define APISERVICE_CMD(path_, arg_type_, result_type_, fn_)                        \
    APISERVICE_CMD_ENTRY(path_, arg_type_, result_type_, fn_)

/**
 * @brief Give a reason for the error that a get, set or command function
 * returns.
 *
 * Call it from a get, set or command function, just before it returns an
 * error code.
 * The text is sent as the detail of the ERROR response, so the client can
 * show why the request failed. It is formatted like printf() and cut to
 * fit in the response (81 bytes with the 85-byte message limit), never
 * inside a UTF-8 character.
 *
 * The detail is cleared before each request. It is ignored when the function
 * returns 0, and a call outside a get, set or command function does nothing.
 *
 * Example: apiservice_error_detail("stop the stream first");
 *
 * @param fmt printf() format of the text, followed by its arguments.
 */
void apiservice_error_detail(const char *fmt, ...)
    __attribute__((format(printf, 1, 2)));

/**
 * @brief Tell the client that the value of a path changed.
 *
 * Call it after the value of path changed, from any task but not from an
 * interrupt. It never blocks: it only marks the path as changed and wakes the
 * API Service task. Between requests, the API Service task reads the current value
 * with the get function of the path and sends it in a NOTIFY message. Several
 * changes before the NOTIFY is sent give one NOTIFY with the latest value.
 *
 * A SET does not notify its own path: the OK confirms it. A set function that
 * changes other paths, or stores another value than the one it received,
 * calls this function for those paths. A command function calls it for the
 * states it changes. The NOTIFY messages are sent after the response to the
 * SET or CMD.
 *
 * Only states are notified. A path that is not a state, or not readable, is
 * ignored.
 *
 * @param path The path, for example "stream.fps_max".
 */
void apiservice_notify(const char *path);

/**
 * @brief Receives one NOTIFY message.
 *
 * Called in the API Service task. The message is only borrowed for the call.
 *
 * @return true if the message was taken. false if the receiver cannot take
 *         it now: the API Service task keeps the notification pending and tries
 *         again after apiservice_notify_handler_ready().
 */
typedef bool (*apiservice_notify_handler_t)(const uint8_t *message,
                                                size_t message_len);

/**
 * @brief Set the function that receives the NOTIFY messages.
 *
 * Set it once, before the transport is started. Until a handler is set,
 * notifications stay pending.
 */
void apiservice_set_notify_handler(apiservice_notify_handler_t handler);

/**
 * @brief Tell the API Service task that the notify handler can take a message
 * again, after it returned false. Any task.
 */
void apiservice_notify_handler_ready(void);

/**
 * @brief Initialize the API Service and create the API Service task.
 *
 * Call this once, before the transport is initialized, so that the task
 * exists before the first request can arrive. Until then every path is
 * unknown.
 *
 * @return 0, or -1 if the task could not be created.
 */
int32_t apiservice_init(void);

/**
 * @brief Receives the response to one request.
 *
 * Called in the API Service task. The response is only borrowed for the call.
 * A response_len of 0 means that there is nothing to send.
 */
typedef void (*apiservice_response_handler_t)(const uint8_t *response,
                                                  size_t response_len);

/**
 * @brief Set the function that receives the responses.
 *
 * Set it once, before the transport that submits requests is started. Until a
 * handler is set, every request is refused.
 *
 * @param handler The response handler, or NULL to remove it.
 */
void apiservice_set_response_handler(
    apiservice_response_handler_t handler);

/**
 * @brief Hand one request over to the API Service task.
 *
 * Copies the request into the request buffer, notifies the API Service task and
 * returns. It never blocks. The request is only borrowed for the call.
 *
 * For every accepted request, the API Service task calls the response handler
 * exactly once, with the response, or with a response length of 0 when there
 * is nothing to send.
 *
 * @param request           Buffer holding the encoded request.
 * @param request_len       Length of request in bytes.
 * @param response_capacity Maximum length of the response in bytes. Limited
 *                          to APISERVICE_MAX_MESSAGE_BYTES.
 *
 * @return true if the request was accepted. false if the API Service task is not
 *         started, no response handler is set, the previous request is still
 *         being handled, request is
 *         NULL, or request_len is larger than APISERVICE_MAX_MESSAGE_BYTES.
 */
bool apiservice_submit_request(const uint8_t *request,
                                   size_t request_len,
                                   size_t response_capacity);

/**
 * @brief Handle one request message and write the response message.
 *
 * Supported request types:
 * - GET: read the value of a state. The response is VALUE.
 * - SET: write a value to a state. The response is OK.
 * - CMD: invoke a command, with or without an argument. The response is OK
 *   for a command without a result type, otherwise VALUE.
 *
 * Any other request type gets an ERROR response. So does a request that
 * fails.
 *
 * @param request           Buffer holding the encoded request.
 * @param request_len       Length of request in bytes.
 * @param response          Out: buffer that receives the encoded response.
 * @param response_capacity Size of response in bytes.
 * @param response_len      Out: length of the response in bytes, 0 if no
 *                          response was written.
 *
 * @return true if a response was written, including an ERROR response.
 *         false if a pointer is NULL, the request is shorter than the
 *         message header, or the response does not fit in response.
 */
bool apiservice_handle_request_message(const uint8_t *request,
                                           size_t request_len,
                                           uint8_t *response,
                                           size_t response_capacity,
                                           size_t *response_len);

/* Implementation details of the registration macros: what the macros
 * expand to and the get and set functions for variables they refer to. Do
 * not use them directly: use APISERVICE_STATE_FN, APISERVICE_VAR,
 * APISERVICE_RANGE, APISERVICE_STRING, APISERVICE_BYTES, APISERVICE_DEBUG or
 * APISERVICE_CMD. They are in this header only because the registration
 * macros expand in the file that uses them. */

/* ctx of the get and set functions for a variable with a range. */
typedef struct {
    void *var;
    int64_t min;
    int64_t max;
} apiservice_range_t;

/* ctx of the get and set functions for a string or bytes buffer. */
typedef struct {
    void *buf;       // the array
    size_t capacity; // size of the array in bytes
    uint8_t *len;    // bytes: number of bytes in use. string: NULL
} apiservice_buffer_t;

/* Get and set functions for variables. ctx points to the variable for the
 * var functions and to a apiservice_range_t for the range functions.
 * The 64-bit functions copy the value inside a critical section. */
uint8_t apiservice_get_var_bool(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_bool(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_u8(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_u8(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_i8(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_i8(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_u16(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_u16(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_i16(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_i16(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_u32(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_u32(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_i32(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_i32(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_u64(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_u64(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_var_i64(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_var_i64(void *ctx, const apiservice_value_t *in);

uint8_t apiservice_get_range_bool(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_bool(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_u8(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_u8(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_i8(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_i8(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_u16(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_u16(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_i16(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_i16(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_u32(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_u32(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_range_i32(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_i32(void *ctx, const apiservice_value_t *in);
/* No range functions for u64: int64_t cannot hold all its limits. */
uint8_t apiservice_get_range_i64(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_range_i64(void *ctx, const apiservice_value_t *in);

/* Get and set functions for a string or bytes buffer. ctx points to a
 * apiservice_buffer_t. They copy the value inside a critical section. The
 * get functions copy it into one buffer shared by all entries and point the
 * value at that buffer. */
uint8_t apiservice_get_string(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_string(void *ctx, const apiservice_value_t *in);
uint8_t apiservice_get_bytes(const void *ctx, apiservice_value_t *out);
uint8_t apiservice_set_bytes(void *ctx, const apiservice_value_t *in);

/* State entry macro. Only the registration macros of states use it. */
#define APISERVICE_STATE_ENTRY(path_, type_, get, set, ctx)                        \
    APISERVICE_STATE_ENTRY_(path_, type_, get, set, ctx, __COUNTER__)

#define APISERVICE_STATE_ENTRY_(path_, type_, get, set, ctx, id)                   \
    APISERVICE_STATE_ENTRY__(path_, type_, get, set, ctx, id)

#define APISERVICE_STATE_ENTRY__(path_, type_, get, set, ctx_, id)                 \
    _Static_assert(sizeof(path_) > 1, "API Service path is empty");                \
    _Static_assert(sizeof(path_) - 1 <= UINT8_MAX, "API Service path too long");   \
    static const apiservice_state_entry_t s_apiservice_state_entry_##id            \
        __attribute__((used, aligned(4), section(".apiservice_state." path_))) = { \
        .path     = path_,                                                         \
        .path_len = sizeof(path_) - 1,                                             \
        .type     = type_,                                                         \
        .get_fn   = get,                                                           \
        .set_fn   = set,                                                           \
        .ctx      = ctx_,                                                          \
    }

/* Command entry macro. Only APISERVICE_CMD uses it. */
#define APISERVICE_CMD_ENTRY(path_, arg_type_, result_type_, fn_)                \
    APISERVICE_CMD_ENTRY_(path_, arg_type_, result_type_, fn_, __COUNTER__)

#define APISERVICE_CMD_ENTRY_(path_, arg_type_, result_type_, fn_, id)           \
    APISERVICE_CMD_ENTRY__(path_, arg_type_, result_type_, fn_, id)

#define APISERVICE_CMD_ENTRY__(path_, arg_type_, result_type_, fn_, id)          \
    _Static_assert(sizeof(path_) > 1, "API Service path is empty");              \
    _Static_assert(sizeof(path_) - 1 <= UINT8_MAX, "API Service path too long"); \
    /* fn_ must name a function, so NULL or a function pointer fails. */         \
    _Static_assert(__builtin_types_compatible_p(                                 \
                       __typeof__(fn_), __typeof__(*(apiservice_cmd_fn_t)0)),    \
                   "API Service command function is not a function of type "    \
                   "apiservice_cmd_fn_t");                                       \
    static const apiservice_cmd_entry_t s_apiservice_cmd_entry_##id              \
        __attribute__((used, aligned(4),                                         \
                       section(".apiservice_cmd." path_))) = {                   \
        .path        = path_,                                                    \
        .path_len    = sizeof(path_) - 1,                                        \
        .arg_type    = arg_type_,                                                \
        .result_type = result_type_,                                             \
        .cmd_fn      = fn_,                                                      \
    }

/* Contract entry macro. Only APISERVICE_CONTRACT uses it. The section name
 * holds the namespace and the ID, separated by '/', which neither can hold:
 * the table is then sorted by namespace, since '/' sorts before every
 * character of a segment, and scripts/check-apiservice-paths.sh can check
 * both. */
#define APISERVICE_CONTRACT_ENTRY(ns_, id_, major_, minor_, flags_)              \
    APISERVICE_CONTRACT_ENTRY_(ns_, id_, major_, minor_, flags_, __COUNTER__)

#define APISERVICE_CONTRACT_ENTRY_(ns_, id_, major_, minor_, flags_, n_)         \
    APISERVICE_CONTRACT_ENTRY__(ns_, id_, major_, minor_, flags_, n_)

/* An entry of meta.schema_module is namespace_len, namespace, id_len, id,
 * major, minor and flags, in one VALUE response: 4 bytes of header and a
 * bytes value. */
#define APISERVICE_CONTRACT_ENTRY__(ns_, id_, major_, minor_, flags_, n_)        \
    _Static_assert(sizeof(ns_) > 1, "API Service contract namespace is empty");  \
    _Static_assert(sizeof(id_) > 1, "API Service contract ID is empty");         \
    _Static_assert((sizeof(ns_) - 1) + (sizeof(id_) - 1) + 5u <=                 \
                       APISERVICE_MAX_MESSAGE_BYTES - 4u,                        \
                   "API Service contract entry does not fit one response");     \
    _Static_assert((major_) >= 0 && (major_) <= UINT8_MAX &&                     \
                       (minor_) >= 0 && (minor_) <= UINT8_MAX,                   \
                   "API Service contract version is not two u8");              \
    _Static_assert(((flags_) & ~APISERVICE_TRUSTED_WRITE) == 0u,                 \
                   "API Service contract flags have a reserved bit set");      \
    static const apiservice_contract_entry_t s_apiservice_contract_entry_##n_    \
        __attribute__((used, aligned(4),                                         \
                       section(".apiservice_contract." ns_ "/" id_))) = {        \
        .ns     = ns_,                                                           \
        .ns_len = sizeof(ns_) - 1,                                               \
        .id     = id_,                                                           \
        .id_len = sizeof(id_) - 1,                                               \
        .major  = (uint8_t)(major_),                                             \
        .minor  = (uint8_t)(minor_),                                             \
        .flags  = (uint8_t)(flags_),                                             \
    }

#define APISERVICE_TYPE_OF(var_) _Generic(&(var_),                         \
    bool *:     APISERVICE_VALUE_TYPE_BOOL,                                \
    uint8_t *:  APISERVICE_VALUE_TYPE_U8,                                  \
    int8_t *:   APISERVICE_VALUE_TYPE_I8,                                  \
    uint16_t *: APISERVICE_VALUE_TYPE_U16,                                 \
    int16_t *:  APISERVICE_VALUE_TYPE_I16,                                 \
    uint32_t *: APISERVICE_VALUE_TYPE_U32,                                 \
    int32_t *:  APISERVICE_VALUE_TYPE_I32,                                 \
    uint64_t *: APISERVICE_VALUE_TYPE_U64,                                 \
    int64_t *:  APISERVICE_VALUE_TYPE_I64)

#define APISERVICE_VAR_GET_FN_OF(var_) _Generic(&(var_),                   \
    bool *:     apiservice_get_var_bool,                                   \
    uint8_t *:  apiservice_get_var_u8,                                     \
    int8_t *:   apiservice_get_var_i8,                                     \
    uint16_t *: apiservice_get_var_u16,                                    \
    int16_t *:  apiservice_get_var_i16,                                    \
    uint32_t *: apiservice_get_var_u32,                                    \
    int32_t *:  apiservice_get_var_i32,                                   \
    uint64_t *: apiservice_get_var_u64,                                   \
    int64_t *:  apiservice_get_var_i64)

#define APISERVICE_VAR_SET_FN_OF(var_) _Generic(&(var_),                   \
    bool *:     apiservice_set_var_bool,                                   \
    uint8_t *:  apiservice_set_var_u8,                                     \
    int8_t *:   apiservice_set_var_i8,                                     \
    uint16_t *: apiservice_set_var_u16,                                    \
    int16_t *:  apiservice_set_var_i16,                                    \
    uint32_t *: apiservice_set_var_u32,                                    \
    int32_t *:  apiservice_set_var_i32,                                   \
    uint64_t *: apiservice_set_var_u64,                                   \
    int64_t *:  apiservice_set_var_i64)

/* The range tables have no uint64_t line, so APISERVICE_RANGE with a
 * uint64_t variable fails to compile. */
#define APISERVICE_RANGE_GET_FN_OF(var_) _Generic(&(var_),                 \
    bool *:     apiservice_get_range_bool,                                 \
    uint8_t *:  apiservice_get_range_u8,                                   \
    int8_t *:   apiservice_get_range_i8,                                   \
    uint16_t *: apiservice_get_range_u16,                                  \
    int16_t *:  apiservice_get_range_i16,                                  \
    uint32_t *: apiservice_get_range_u32,                                  \
    int32_t *:  apiservice_get_range_i32,                                 \
    int64_t *:  apiservice_get_range_i64)

#define APISERVICE_RANGE_SET_FN_OF(var_) _Generic(&(var_),                 \
    bool *:     apiservice_set_range_bool,                                 \
    uint8_t *:  apiservice_set_range_u8,                                   \
    int8_t *:   apiservice_set_range_i8,                                   \
    uint16_t *: apiservice_set_range_u16,                                  \
    int16_t *:  apiservice_set_range_i16,                                  \
    uint32_t *: apiservice_set_range_u32,                                  \
    int32_t *:  apiservice_set_range_i32,                                 \
    int64_t *:  apiservice_set_range_i64)

#define APISERVICE_GET_IF_R(fn)  fn
#define APISERVICE_GET_IF_W(fn)  NULL
#define APISERVICE_GET_IF_RW(fn) fn

#define APISERVICE_SET_IF_R(fn)  NULL
#define APISERVICE_SET_IF_W(fn)  fn
#define APISERVICE_SET_IF_RW(fn) fn

/* The cast removes const from the range, because the entry has one ctx for
 * both functions and a set function may write through it. The range functions
 * only read the range. */
#define APISERVICE_RANGE_(path_, var_, min_, max_, id)                            \
    APISERVICE_RANGE__(path_, var_, min_, max_, id)

#define APISERVICE_RANGE__(path_, var_, min_, max_, id)                           \
    _Static_assert((min_) <= (max_), "range min is greater than max");         \
    static const apiservice_range_t s_apiservice_range_##id = {        \
        .var = &(var_), .min = (min_), .max = (max_),                          \
    };                                                                         \
    APISERVICE_STATE_ENTRY(path_, APISERVICE_TYPE_OF(var_),                    \
                           APISERVICE_RANGE_GET_FN_OF(var_),                   \
                           APISERVICE_RANGE_SET_FN_OF(var_),                   \
                           (void *)&s_apiservice_range_##id)

/* The checks select on &buf: for an array of N elements of the right type
 * it is a pointer to that array type, for a pointer or another element type
 * it is not. The cast removes const from the descriptor, as for the range. */
#define APISERVICE_STRING_(path_, buf_, access_, id)                              \
    APISERVICE_STRING__(path_, buf_, access_, id)

#define APISERVICE_STRING__(path_, buf_, access_, id)                             \
    _Static_assert(_Generic(&(buf_), char (*)[sizeof(buf_)]: 1, default: 0),   \
                   "APISERVICE_STRING needs a char array, not a pointer");     \
    _Static_assert(sizeof(buf_) <= UINT8_MAX + 1u,                             \
                   "APISERVICE_STRING array is larger than 256 bytes");        \
    static const apiservice_buffer_t s_apiservice_buffer_##id = {              \
        .buf = (buf_), .capacity = sizeof(buf_), .len = NULL,                  \
    };                                                                         \
    APISERVICE_STATE_ENTRY(path_, APISERVICE_VALUE_TYPE_STRING,                \
                           APISERVICE_GET_IF_##access_(apiservice_get_string), \
                           APISERVICE_SET_IF_##access_(apiservice_set_string), \
                           (void *)&s_apiservice_buffer_##id)

#define APISERVICE_BYTES_(path_, buf_, len_, access_, id)                         \
    APISERVICE_BYTES__(path_, buf_, len_, access_, id)

#define APISERVICE_BYTES__(path_, buf_, len_, access_, id)                        \
    _Static_assert(_Generic(&(buf_), uint8_t (*)[sizeof(buf_)]: 1, default: 0),\
                   "APISERVICE_BYTES needs a uint8_t array, not a pointer");   \
    _Static_assert(sizeof(buf_) <= UINT8_MAX,                                  \
                   "APISERVICE_BYTES array is larger than 255 bytes");         \
    _Static_assert(_Generic(&(len_), uint8_t *: 1, default: 0),                \
                   "APISERVICE_BYTES length variable is not a uint8_t");       \
    static const apiservice_buffer_t s_apiservice_buffer_##id = {              \
        .buf = (buf_), .capacity = sizeof(buf_), .len = &(len_),               \
    };                                                                         \
    APISERVICE_STATE_ENTRY(path_, APISERVICE_VALUE_TYPE_BYTES,                 \
                           APISERVICE_GET_IF_##access_(apiservice_get_bytes),  \
                           APISERVICE_SET_IF_##access_(apiservice_set_bytes),  \
                           (void *)&s_apiservice_buffer_##id)

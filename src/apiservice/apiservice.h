/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "apiservice_entry.h"
#include "apiservice_helpers.h"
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
 * @brief Initialize the API Service.
 *
 * Call this once before the first request is handled. Until then every
 * path is unknown.
 */
void apiservice_init(void);

/**
 * @brief Create the API Service task.
 *
 * Call this once, after apiservice_init() and before the transport starts
 * to submit requests, so that the task exists before the first request can
 * arrive.
 */
void apiservice_start(void);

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

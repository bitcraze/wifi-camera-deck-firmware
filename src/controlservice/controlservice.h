#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "controlservice_entry.h"
#include "controlservice_helpers.h"
#include "controlservice_protocol.h"
#include "controlservice_value.h"

#define CONTROLSERVICE_CONTRACT_ID "bitcraze.control"
#define CONTROLSERVICE_CONTRACT_ID_LEN (sizeof(CONTROLSERVICE_CONTRACT_ID) - 1u)
#define CONTROLSERVICE_VERSION_MAJOR 0u
#define CONTROLSERVICE_VERSION_MINOR 0u
#define CONTROLSERVICE_RX_CREDIT 1u

/* Size of the request buffer and of the response buffer of the control task.
 * A request or a response is at most one Link unit, and the deck never
 * negotiates a payload larger than this. */
#define CONTROLSERVICE_MAX_MESSAGE_BYTES 64u

/* Registration macros. Use one of these at file scope to register a path. */

/* Get and set functions written for this entry. Pass NULL for a function
 * that the entry does not have. */
#define CONTROL_FN(path_, type_, get, set)                                     \
    CONTROL(path_, type_, get, set, NULL)

/* A plain variable. access is R, W or RW. */
#define CONTROL_VAR(path_, var_, access_)                                      \
    CONTROL(path_, CONTROLSERVICE_TYPE_OF(var_),                               \
               CONTROLSERVICE_GET_IF_##access_(CONTROLSERVICE_VAR_GET_FN_OF(var_)), \
               CONTROLSERVICE_SET_IF_##access_(CONTROLSERVICE_VAR_SET_FN_OF(var_)), \
               &(var_))

/* A variable with a range check on SET. The path is read-write. */
#define CONTROL_RANGE(path_, var_, min_, max_)                                 \
    CONTROL_RANGE_(path_, var_, min_, max_, __COUNTER__)

/* A variable for development, read-write, under the path debug.<var>. */
#define CONTROL_DEBUG(var_) CONTROL_VAR("debug." #var_, var_, RW)

/**
 * @brief Give a reason for the error that a get or set function returns.
 *
 * Call it from a get or set function, just before it returns an error code.
 * The text is sent as the detail of the ERROR response, so the client can
 * show why the request failed. It is formatted like printf() and cut to
 * fit in the response (60 bytes with the 64-byte message limit), never
 * inside a UTF-8 character.
 *
 * The detail is cleared before each request. It is ignored when the function
 * returns 0, and a call outside a get or set function does nothing.
 *
 * Example: controlservice_error_detail("stop the stream first");
 *
 * @param fmt printf() format of the text, followed by its arguments.
 */
void controlservice_error_detail(const char *fmt, ...)
    __attribute__((format(printf, 1, 2)));

/**
 * @brief Tell the client that the value of a path changed.
 *
 * Call it after the value of path changed, from any task but not from an
 * interrupt. It never blocks: it only marks the path as changed and wakes the
 * control task. Between requests, the control task reads the current value
 * with the get function of the path and sends it in a NOTIFY message. Several
 * changes before the NOTIFY is sent give one NOTIFY with the latest value.
 *
 * A SET does not notify its own path: the OK confirms it. A set function that
 * changes other paths, or stores another value than the one it received,
 * calls this function for those paths. The NOTIFY messages are sent after
 * the response to the SET.
 *
 * A path that is unknown or not readable is ignored.
 *
 * @param path The path, for example "stream.fps_max".
 */
void controlservice_notify(const char *path);

/**
 * @brief Receives one NOTIFY message.
 *
 * Called in the control task. The message is only borrowed for the call.
 *
 * @return true if the message was taken. false if the receiver cannot take
 *         it now: the control task keeps the notification pending and tries
 *         again after controlservice_notify_handler_ready().
 */
typedef bool (*controlservice_notify_handler_t)(const uint8_t *message,
                                                size_t message_len);

/**
 * @brief Set the function that receives the NOTIFY messages.
 *
 * Set it once, before the transport is started. Until a handler is set,
 * notifications stay pending.
 */
void controlservice_set_notify_handler(controlservice_notify_handler_t handler);

/**
 * @brief Tell the control task that the notify handler can take a message
 * again, after it returned false. Any task.
 */
void controlservice_notify_handler_ready(void);

/**
 * @brief Initialize the control service.
 *
 * Call this once before the first request is handled. Until then every
 * path is unknown.
 */
void controlservice_init(void);

/**
 * @brief Create the control task.
 *
 * Call this once, after controlservice_init() and before the transport starts
 * to submit requests, so that the task exists before the first request can
 * arrive.
 */
void controlservice_start(void);

/**
 * @brief Receives the response to one request.
 *
 * Called in the control task. The response is only borrowed for the call.
 * A response_len of 0 means that there is nothing to send.
 */
typedef void (*controlservice_response_handler_t)(const uint8_t *response,
                                                  size_t response_len);

/**
 * @brief Set the function that receives the responses.
 *
 * Set it once, before the transport that submits requests is started. Until a
 * handler is set, every request is refused.
 *
 * @param handler The response handler, or NULL to remove it.
 */
void controlservice_set_response_handler(
    controlservice_response_handler_t handler);

/**
 * @brief Hand one request over to the control task.
 *
 * Copies the request into the request buffer, notifies the control task and
 * returns. It never blocks. The request is only borrowed for the call.
 *
 * For every accepted request, the control task calls the response handler
 * exactly once, with the response, or with a response length of 0 when there
 * is nothing to send.
 *
 * @param request           Buffer holding the encoded request.
 * @param request_len       Length of request in bytes.
 * @param response_capacity Maximum length of the response in bytes. Limited
 *                          to CONTROLSERVICE_MAX_MESSAGE_BYTES.
 *
 * @return true if the request was accepted. false if the control task is not
 *         started, no response handler is set, the previous request is still
 *         being handled, request is
 *         NULL, or request_len is larger than CONTROLSERVICE_MAX_MESSAGE_BYTES.
 */
bool controlservice_submit_request(const uint8_t *request,
                                   size_t request_len,
                                   size_t response_capacity);

/**
 * @brief Handle one request message and write the response message.
 *
 * Supported request types:
 * - GET: read the value of a path. The response is VALUE.
 * - SET: write a value to a path. The response is OK.
 *
 * Any other request type, including CMD, gets an ERROR response. So does a
 * GET or SET request that fails.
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
bool controlservice_handle_request_message(const uint8_t *request,
                                           size_t request_len,
                                           uint8_t *response,
                                           size_t response_capacity,
                                           size_t *response_len);

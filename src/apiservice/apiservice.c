/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#include "apiservice.h"
#include "apiservice_error.h"
#include "apiservice_notify.h"
#include "apiservice_registry.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "app_config.h"

#define APISERVICE_TASK_STACK_WORDS 1024u

/* A request or response starts with one operation byte and one request id
 * byte. */
#define APISERVICE_MESSAGE_HEADER_SIZE 2u

/* An ERROR response is the header, one error code byte and one detail length
 * byte, followed by the detail. */
#define APISERVICE_ERROR_RESPONSE_SIZE 4u

_Static_assert(APISERVICE_ERROR_DETAIL_MAX_BYTES ==
                   APISERVICE_MAX_MESSAGE_BYTES -
                       APISERVICE_ERROR_RESPONSE_SIZE,
               "the longest detail must fill an ERROR response");

static bool is_letter(uint8_t ch)
{
    return (ch >= (uint8_t)'a' && ch <= (uint8_t)'z') ||
           (ch >= (uint8_t)'A' && ch <= (uint8_t)'Z');
}

static bool is_digit(uint8_t ch)
{
    return ch >= (uint8_t)'0' && ch <= (uint8_t)'9';
}

static bool is_segment_start(uint8_t ch)
{
    return is_letter(ch) || is_digit(ch);
}

static bool is_segment_body(uint8_t ch)
{
    return is_segment_start(ch) || ch == (uint8_t)'_';
}

/**
 * @brief Parse a length-prefixed path at *cursor in message.
 *
 * The encoding is one length byte followed by that many path bytes. The
 * path must be one or more dot-separated segments, each starting with
 * [A-Za-z0-9] and continuing with [A-Za-z0-9_] (e.g. "meta.schema_modules").
 *
 * @param message     Buffer holding the encoded message.
 * @param message_len Total length of message in bytes.
 * @param cursor      In: offset of the length byte.
 *                    Out: offset just past the path on success; may be
 *                    partially advanced on failure.
 * @param path        Out: points to the path bytes inside message (not
 *                    copied, not NUL-terminated).
 * @param path_len    Out: length of the path in bytes.
 *
 * @return true if a well-formed path was found, false if the message is
 *         truncated or the path is empty or malformed.
 */
static bool parse_path(const uint8_t *message,
                       size_t message_len,
                       size_t *cursor,
                       const uint8_t **path,
                       size_t *path_len)
{
    bool segment_start = true;

    if (*cursor >= message_len) {
        return false;
    }

    *path_len = message[*cursor];
    *cursor += 1u;
    if (*path_len == 0u || *path_len > message_len - *cursor) {
        return false;
    }

    *path = &message[*cursor];
    for (size_t i = 0u; i < *path_len; i++) {
        const uint8_t ch = (*path)[i];

        if (segment_start) {
            if (!is_segment_start(ch)) {
                return false;
            }
            segment_start = false;
        } else if (ch == (uint8_t)'.') {
            segment_start = true;
        } else if (!is_segment_body(ch)) {
            return false;
        }
    }

    if (segment_start) {
        return false;
    }

    *cursor += *path_len;
    return true;
}

static bool has_trailing_bytes(size_t message_len, size_t cursor)
{
    return cursor != message_len;
}

/* The detail set with apiservice_error_detail() during the request is
 * sent with the error, cut to what fits in response. */
static bool write_error(uint8_t request_id,
                        uint8_t error_code,
                        uint8_t *response,
                        size_t response_capacity,
                        size_t *response_len)
{
    const uint8_t *detail = NULL;
    size_t detail_len = apiservice_error_detail_get(&detail);

    if (response_capacity < APISERVICE_ERROR_RESPONSE_SIZE) {
        return false;
    }

    detail_len = apiservice_utf8_prefix_len(
        detail, detail_len,
        response_capacity - APISERVICE_ERROR_RESPONSE_SIZE);
    response[0] = APISERVICE_OP_ERROR;
    response[1] = request_id;
    response[2] = error_code;
    response[3] = (uint8_t)detail_len;
    if (detail_len > 0u) {
        memcpy(&response[APISERVICE_ERROR_RESPONSE_SIZE], detail, detail_len);
    }
    *response_len = APISERVICE_ERROR_RESPONSE_SIZE + detail_len;
    return true;
}

/* Name of a value type, as the client libraries call it. The argument type
 * and the result type of a command without one are called none. */
static const char *type_name(uint8_t type)
{
    switch (type) {
    case APISERVICE_CMD_NONE: return "none";
    case APISERVICE_VALUE_TYPE_NULL: return "null";
    case APISERVICE_VALUE_TYPE_BOOL: return "bool";
    case APISERVICE_VALUE_TYPE_U8: return "u8";
    case APISERVICE_VALUE_TYPE_I8: return "i8";
    case APISERVICE_VALUE_TYPE_U16: return "u16";
    case APISERVICE_VALUE_TYPE_I16: return "i16";
    case APISERVICE_VALUE_TYPE_U32: return "u32";
    case APISERVICE_VALUE_TYPE_I32: return "i32";
    case APISERVICE_VALUE_TYPE_U64: return "u64";
    case APISERVICE_VALUE_TYPE_I64: return "i64";
    case APISERVICE_VALUE_TYPE_STRING: return "string";
    case APISERVICE_VALUE_TYPE_BYTES: return "bytes";
    default: return "unknown";
    }
}

static bool write_ok(uint8_t request_id,
                     uint8_t *response,
                     size_t response_capacity,
                     size_t *response_len)
{
    if (response_capacity < APISERVICE_MESSAGE_HEADER_SIZE) {
        return false;
    }

    response[0] = APISERVICE_OP_OK;
    response[1] = request_id;
    *response_len = APISERVICE_MESSAGE_HEADER_SIZE;
    return true;
}

/* A VALUE response with value, or ERROR internal_error if the value does
 * not fit in response. */
static bool write_value(uint8_t request_id,
                        const apiservice_value_t *value,
                        uint8_t *response,
                        size_t response_capacity,
                        size_t *response_len)
{
    size_t value_len = 0u;

    if (response_capacity < APISERVICE_MESSAGE_HEADER_SIZE ||
        !apiservice_encode_value(
            value, &response[APISERVICE_MESSAGE_HEADER_SIZE],
            response_capacity - APISERVICE_MESSAGE_HEADER_SIZE,
            &value_len)) {
        /* A length above the field is never read: it may be a fault in the
         * function that gave the value. */
        if (value->type == APISERVICE_VALUE_TYPE_STRING &&
            value->len <= UINT8_MAX &&
            !apiservice_string_is_valid(value->data, value->len)) {
            apiservice_error_detail("string has NUL or invalid UTF-8");
        }
        return write_error(request_id, APISERVICE_ERROR_INTERNAL_ERROR,
                           response, response_capacity, response_len);
    }

    response[0] = APISERVICE_OP_VALUE;
    response[1] = request_id;
    *response_len = APISERVICE_MESSAGE_HEADER_SIZE + value_len;
    return true;
}

/**
 * @brief Handle a GET request for path and write the response.
 *
 * The response is VALUE with the value of the path on success. It is ERROR
 * if the path is unknown, the path is not readable, the get function
 * returns an error code, or the value cannot be encoded into response.
 *
 * @param request_id        Request id, copied to the response.
 * @param path              Path bytes (not NUL-terminated).
 * @param path_len          Length of path in bytes.
 * @param response          Out: buffer that receives the encoded response.
 * @param response_capacity Size of response in bytes.
 * @param response_len      Out: length of the response in bytes. Not
 *                          written on failure.
 *
 * @return true if a response was written, including an ERROR response.
 *         false if response is too small to hold the response.
 */
static bool handle_get(uint8_t request_id,
                       const uint8_t *path,
                       size_t path_len,
                       uint8_t *response,
                       size_t response_capacity,
                       size_t *response_len)
{
    const apiservice_state_entry_t *entry =
        apiservice_find_state_entry(path, path_len);
    apiservice_value_t out = {0};
    uint8_t error_code;

    if (entry == NULL) {
        return write_error(request_id, APISERVICE_ERROR_UNKNOWN_PATH,
                           response, response_capacity, response_len);
    }
    if (entry->get_fn == NULL) {
        return write_error(request_id,
                           APISERVICE_ERROR_OPERATION_NOT_SUPPORTED,
                           response, response_capacity, response_len);
    }

    out.type = entry->type;
    error_code = entry->get_fn(entry->ctx, &out);
    if (error_code != 0u) {
        return write_error(request_id, error_code,
                           response, response_capacity, response_len);
    }

    return write_value(request_id, &out,
                       response, response_capacity, response_len);
}

/**
 * @brief Handle a SET request for path and write the response.
 *
 * The response is OK on success. It is ERROR if the path is unknown, the
 * path is not writable, the type of in differs from the type of the path,
 * or the set function returns an error code.
 *
 * @param request_id        Request id, copied to the response.
 * @param path              Path bytes (not NUL-terminated).
 * @param path_len          Length of path in bytes.
 * @param in                Decoded value to write.
 * @param response          Out: buffer that receives the encoded response.
 * @param response_capacity Size of response in bytes.
 * @param response_len      Out: length of the response in bytes. Not
 *                          written on failure.
 *
 * @return true if a response was written, including an ERROR response.
 *         false if response is too small to hold the response.
 */
static bool handle_set(uint8_t request_id,
                       const uint8_t *path,
                       size_t path_len,
                       const apiservice_value_t *in,
                       uint8_t *response,
                       size_t response_capacity,
                       size_t *response_len)
{
    const apiservice_state_entry_t *entry =
        apiservice_find_state_entry(path, path_len);
    uint8_t error_code;

    if (entry == NULL) {
        return write_error(request_id, APISERVICE_ERROR_UNKNOWN_PATH,
                           response, response_capacity, response_len);
    }
    if (entry->set_fn == NULL) {
        return write_error(request_id,
                           APISERVICE_ERROR_OPERATION_NOT_SUPPORTED,
                           response, response_capacity, response_len);
    }
    if (in->type != entry->type) {
        apiservice_error_detail("expected %s, got %s",
                                    type_name(entry->type), type_name(in->type));
        return write_error(request_id,
                           APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                           response, response_capacity, response_len);
    }

    error_code = entry->set_fn(entry->ctx, in);
    if (error_code != 0u) {
        return write_error(request_id, error_code,
                           response, response_capacity, response_len);
    }

    return write_ok(request_id, response, response_capacity, response_len);
}

/**
 * @brief Handle a CMD request for path and write the response.
 *
 * The response is OK on success for a command without a result type, and
 * VALUE with the result otherwise. It is ERROR if the path is not a command,
 * the argument does not match the argument type of the command, the command
 * function returns an error code, or the result cannot be encoded into
 * response.
 *
 * @param request_id        Request id, copied to the response.
 * @param path              Path bytes (not NUL-terminated).
 * @param path_len          Length of path in bytes.
 * @param arg               Decoded argument, or NULL if the request has none.
 * @param response          Out: buffer that receives the encoded response.
 * @param response_capacity Size of response in bytes.
 * @param response_len      Out: length of the response in bytes. Not
 *                          written on failure.
 *
 * @return true if a response was written, including an ERROR response.
 *         false if response is too small to hold the response.
 */
static bool handle_cmd(uint8_t request_id,
                       const uint8_t *path,
                       size_t path_len,
                       const apiservice_value_t *arg,
                       uint8_t *response,
                       size_t response_capacity,
                       size_t *response_len)
{
    const apiservice_cmd_entry_t *cmd =
        apiservice_find_cmd_entry(path, path_len);
    /* A decoded value never has the type APISERVICE_CMD_NONE. */
    const uint8_t arg_type = arg == NULL ? APISERVICE_CMD_NONE : arg->type;
    const bool has_result = cmd != NULL &&
                            cmd->result_type != APISERVICE_CMD_NONE;
    apiservice_value_t out = {0};
    uint8_t error_code;

    if (cmd == NULL) {
        return write_error(request_id, APISERVICE_ERROR_UNKNOWN_PATH,
                           response, response_capacity, response_len);
    }
    if (arg_type != cmd->arg_type) {
        apiservice_error_detail("expected %s, got %s",
                                type_name(cmd->arg_type), type_name(arg_type));
        return write_error(request_id,
                           APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE,
                           response, response_capacity, response_len);
    }

    if (has_result) {
        out.type = cmd->result_type;
    }
    error_code = cmd->cmd_fn(arg, has_result ? &out : NULL);
    if (error_code != 0u) {
        return write_error(request_id, error_code,
                           response, response_capacity, response_len);
    }

    if (!has_result) {
        return write_ok(request_id, response, response_capacity, response_len);
    }
    return write_value(request_id, &out,
                       response, response_capacity, response_len);
}

static bool handle_request(const uint8_t *request,
                           size_t request_len,
                           uint8_t *response,
                           size_t response_capacity,
                           size_t *response_len)
{
    size_t cursor = APISERVICE_MESSAGE_HEADER_SIZE;
    const uint8_t *path = NULL;
    size_t path_len = 0u;
    uint8_t kind = 0u;
    uint8_t request_id = 0u;
    apiservice_value_t value;

    if (response_len == NULL) {
        return false;
    }

    *response_len = 0u;

    if (request == NULL || response == NULL ||
        request_len < APISERVICE_MESSAGE_HEADER_SIZE) {
        return false;
    }

    kind = request[0];
    request_id = request[1];

    switch (kind) {
    case APISERVICE_OP_GET:
        if (!parse_path(request, request_len, &cursor, &path, &path_len) ||
            has_trailing_bytes(request_len, cursor)) {
            return write_error(request_id,
                               APISERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }

        return handle_get(request_id, path, path_len,
                          response, response_capacity, response_len);

    case APISERVICE_OP_SET:
        if (!parse_path(request, request_len, &cursor, &path, &path_len) ||
            !apiservice_decode_value(request, request_len, &cursor, &value) ||
            has_trailing_bytes(request_len, cursor)) {
            return write_error(request_id,
                               APISERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }

        return handle_set(request_id, path, path_len, &value,
                          response, response_capacity, response_len);

    case APISERVICE_OP_CMD:
        if (!parse_path(request, request_len, &cursor, &path, &path_len)) {
            return write_error(request_id,
                               APISERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }
        /* No bytes after the path: the command has no argument. */
        if (!has_trailing_bytes(request_len, cursor)) {
            return handle_cmd(request_id, path, path_len, NULL,
                              response, response_capacity, response_len);
        }
        if (!apiservice_decode_value(request, request_len, &cursor, &value) ||
            has_trailing_bytes(request_len, cursor)) {
            return write_error(request_id,
                               APISERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }

        return handle_cmd(request_id, path, path_len, &value,
                          response, response_capacity, response_len);

    default:
        return write_error(request_id,
                           APISERVICE_ERROR_UNKNOWN_OPERATION,
                           response,
                           response_capacity,
                           response_len);
    }
}

bool apiservice_handle_request_message(const uint8_t *request,
                                           size_t request_len,
                                           uint8_t *response,
                                           size_t response_capacity,
                                           size_t *response_len)
{
    bool written;

    /* A detail belongs to one request: clear it before and after. */
    apiservice_error_detail_begin();
    written = handle_request(request, request_len, response, response_capacity,
                             response_len);
    apiservice_error_detail_end();
    return written;
}

/* The API Service task. With one API Service RX slot, at most one request exists at
 * any time, so one request buffer and one response buffer are enough. */
static TaskHandle_t s_apiservice_task;
static uint8_t s_request[APISERVICE_MAX_MESSAGE_BYTES];
static size_t s_request_len;
static size_t s_response_capacity;
static uint8_t s_response[APISERVICE_MAX_MESSAGE_BYTES];
/* Set before the first request is submitted, so the API Service task reads it
 * without a lock. */
static apiservice_response_handler_t s_response_handler;
static apiservice_notify_handler_t s_notify_handler;
static uint8_t s_notify_message[APISERVICE_MAX_MESSAGE_BYTES];
/* Set by apiservice_submit_request(), cleared by the API Service task. */
static volatile bool s_request_in_progress;

/* Hand pending notifications to the notify handler, one at a time, until
 * none is pending, the handler is busy, or a request arrives. */
static void send_pending_notifications(void)
{
    size_t index;
    size_t message_len;

    if (s_notify_handler == NULL) {
        return;
    }
    while (!s_request_in_progress && apiservice_notify_take(&index)) {
        if (!apiservice_notify_build(index, s_notify_message,
                                         sizeof(s_notify_message),
                                         &message_len)) {
            continue;
        }
        if (!s_notify_handler(s_notify_message, message_len)) {
            apiservice_notify_restore(index);
            return;
        }
    }
}

static void handle_submitted_request(void)
{
    size_t response_len = 0u;

    if (!apiservice_handle_request_message(s_request,
                                               s_request_len,
                                               s_response,
                                               s_response_capacity,
                                               &response_len)) {
        response_len = 0u;
    }

    /* Accept the next request before the response is handed over. Once
     * the runtime has the response, it can send it and give the client
     * new credit, and the next request can arrive before this task runs
     * again. The buffers are free: the next request cannot arrive before
     * the runtime has copied the response. */
    s_request_in_progress = false;
    s_response_handler(s_response, response_len);
}

static void apiservice_task(void *context)
{
    (void)context;
    while (1) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (s_request_in_progress) {
            handle_submitted_request();
        }
        /* After the response: the NOTIFY messages that a SET raised are
         * handed over after its OK. */
        send_pending_notifications();
    }
}

void apiservice_wake_task(void)
{
    if (s_apiservice_task != NULL) {
        xTaskNotifyGive(s_apiservice_task);
    }
}

void apiservice_set_notify_handler(apiservice_notify_handler_t handler)
{
    s_notify_handler = handler;
}

void apiservice_notify_handler_ready(void)
{
    apiservice_wake_task();
}

/* Symbols of the linker script, at the start and the end of the entry tables.
 * They are an accepted exception to the coding rule that global variables
 * may not be defined: the linker script defines them, and this file only
 * declares them. The host tests get them from a linker script fragment. */
extern const apiservice_state_entry_t g_apiservice_state_start[];
extern const apiservice_state_entry_t g_apiservice_state_end[];
extern const apiservice_cmd_entry_t g_apiservice_cmd_start[];
extern const apiservice_cmd_entry_t g_apiservice_cmd_end[];

void apiservice_init(void)
{
    apiservice_init_registry(
        g_apiservice_state_start,
        (size_t)(g_apiservice_state_end - g_apiservice_state_start),
        g_apiservice_cmd_start,
        (size_t)(g_apiservice_cmd_end - g_apiservice_cmd_start));
    apiservice_notify_reset();
}

void apiservice_start(void)
{
    if (xTaskCreate(apiservice_task,
                    "apiservice",
                    APISERVICE_TASK_STACK_WORDS,
                    NULL,
                    TASK_PRIORITY_APISERVICE,
                    &s_apiservice_task) != pdPASS) {
        while (1) {
        }
    }
}

void apiservice_set_response_handler(
    apiservice_response_handler_t handler)
{
    s_response_handler = handler;
}

bool apiservice_submit_request(const uint8_t *request,
                                   size_t request_len,
                                   size_t response_capacity)
{
    bool in_progress;

    if (s_apiservice_task == NULL || s_response_handler == NULL ||
        request == NULL || request_len > sizeof(s_request)) {
        return false;
    }

    taskENTER_CRITICAL();
    in_progress = s_request_in_progress;
    s_request_in_progress = true;
    taskEXIT_CRITICAL();
    if (in_progress) {
        return false;
    }

    memcpy(s_request, request, request_len);
    s_request_len = request_len;
    s_response_capacity = response_capacity < sizeof(s_response) ?
                              response_capacity : sizeof(s_response);
    xTaskNotifyGive(s_apiservice_task);
    return true;
}

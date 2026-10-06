#include "controlservice.h"
#include "value.h"

#include <string.h>

static const uint8_t s_schema_modules_path[] = {
    'm', 'e', 't', 'a', '.', 's', 'c', 'h', 'e', 'm', 'a',
    '_', 'm', 'o', 'd', 'u', 'l', 'e', 's',
};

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
                       uint16_t message_len,
                       uint16_t *cursor,
                       const uint8_t **path,
                       uint8_t *path_len)
{
    bool segment_start = true;

    if (*cursor >= message_len) {
        return false;
    }

    *path_len = message[*cursor];
    *cursor = (uint16_t)(*cursor + 1u);
    if (*path_len == 0u || *path_len > message_len - *cursor) {
        return false;
    }

    *path = &message[*cursor];
    for (uint8_t i = 0u; i < *path_len; i++) {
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

    *cursor = (uint16_t)(*cursor + *path_len);
    return true;
}

/**
 * @brief Validate a type-length-value encoded value at *cursor in message.
 *
 * The encoding is one type byte, one length byte, then that many payload
 * bytes. The length must match the type: 0 for null, 1 for bool (false or
 * true only), u8 and i8, 2 for u16 and i16, 4 for u32, i32 and ipv4, and
 * 8 for u64 and i64. String payloads may be any length but must not
 * contain NUL bytes. Bytes payloads may be any length and content.
 *
 * The value is only checked, not decoded or copied.
 *
 * @param message     Buffer holding the encoded message.
 * @param message_len Total length of message in bytes.
 * @param cursor      In: offset of the type byte (must be <= message_len).
 *                    Out: offset just past the payload on success; may be
 *                    partially advanced on failure.
 *
 * @return true if a well-formed value was found, false if the message is
 *         truncated, the type is unknown, or the length or payload is
 *         invalid for the type.
 */
static bool is_value_valid(const uint8_t *message, uint16_t message_len, uint16_t *cursor)
{
    uint8_t type;
    uint8_t len;

    if ((uint16_t)(message_len - *cursor) < 2u) {
        return false;
    }

    type = message[*cursor];
    len = message[(uint16_t)(*cursor + 1u)];
    *cursor = (uint16_t)(*cursor + 2u);
    if (len > message_len - *cursor) {
        return false;
    }

    switch (type) {
    case CONTROLSERVICE_VALUE_TYPE_NULL:
        if (len != 0u) {
            return false;
        }
        break;
    case CONTROLSERVICE_VALUE_TYPE_BOOL:
        if (len != 1u ||
            (message[*cursor] != CONTROLSERVICE_VALUE_BOOL_FALSE &&
             message[*cursor] != CONTROLSERVICE_VALUE_BOOL_TRUE)) {
            return false;
        }
        break;
    case CONTROLSERVICE_VALUE_TYPE_U8:
    case CONTROLSERVICE_VALUE_TYPE_I8:
        if (len != 1u) {
            return false;
        }
        break;
    case CONTROLSERVICE_VALUE_TYPE_U16:
    case CONTROLSERVICE_VALUE_TYPE_I16:
        if (len != 2u) {
            return false;
        }
        break;
    case CONTROLSERVICE_VALUE_TYPE_U32:
    case CONTROLSERVICE_VALUE_TYPE_I32:
    case CONTROLSERVICE_VALUE_TYPE_IPV4:
        if (len != 4u) {
            return false;
        }
        break;
    case CONTROLSERVICE_VALUE_TYPE_U64:
    case CONTROLSERVICE_VALUE_TYPE_I64:
        if (len != 8u) {
            return false;
        }
        break;
    case CONTROLSERVICE_VALUE_TYPE_STRING:
        for (uint8_t i = 0u; i < len; i++) {
            if (message[(uint16_t)(*cursor + i)] == 0u) {
                return false;
            }
        }
        break;
    case CONTROLSERVICE_VALUE_TYPE_BYTES:
        break;
    default:
        return false;
    }

    *cursor = (uint16_t)(*cursor + len);
    return true;
}

static bool path_is_schema_modules(const uint8_t *path, uint8_t path_len)
{
    return path_len == sizeof(s_schema_modules_path) &&
           memcmp(path, s_schema_modules_path, sizeof(s_schema_modules_path)) == 0;
}

static bool has_trailing_bytes(uint16_t message_len, uint16_t cursor)
{
    return cursor != message_len;
}

static bool write_error(uint8_t request_id,
                        uint8_t error_code,
                        uint8_t *response,
                        size_t response_capacity,
                        uint16_t *response_len)
{
    if (response_capacity < 4u) {
        return false;
    }

    response[0] = CONTROLSERVICE_OP_ERROR;
    response[1] = request_id;
    response[2] = error_code;
    response[3] = 0u;
    *response_len = 4u;
    return true;
}

static bool write_empty_schema_modules(uint8_t request_id,
                                       uint8_t *response,
                                       size_t response_capacity,
                                       uint16_t *response_len)
{
    if (response_capacity < 5u) {
        return false;
    }

    response[0] = CONTROLSERVICE_OP_VALUE;
    response[1] = request_id;
    response[2] = CONTROLSERVICE_VALUE_TYPE_BYTES;
    response[3] = 1u;
    response[4] = 0u;
    *response_len = 5u;
    return true;
}

bool controlservice_handle_request_message(const uint8_t *request,
                                           uint16_t request_len,
                                           uint8_t *response,
                                           size_t response_capacity,
                                           uint16_t *response_len)
{
    uint16_t cursor = 2u;
    const uint8_t *path = NULL;
    uint8_t path_len = 0u;
    uint8_t kind = 0u;
    uint8_t request_id = 0u;
    bool is_path_well_formed = false;

    if (response_len == NULL) {
        return false;
    }

    *response_len = 0u;

    if (request == NULL || response == NULL || request_len < 2u) {
        return false;
    }

    kind = request[0];
    request_id = request[1];

    switch (kind) {
    case CONTROLSERVICE_OP_GET:
        is_path_well_formed = parse_path(request, request_len, &cursor, &path, &path_len);
        if (!is_path_well_formed ||
            has_trailing_bytes(request_len, cursor)) {
            return write_error(request_id,
                               CONTROLSERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }

        if (path_is_schema_modules(path, path_len)) {
            return write_empty_schema_modules(request_id,
                                              response,
                                              response_capacity,
                                              response_len);
        }

        return write_error(request_id,
                           CONTROLSERVICE_ERROR_UNKNOWN_PATH,
                           response,
                           response_capacity,
                           response_len);

    case CONTROLSERVICE_OP_SET:
        is_path_well_formed = parse_path(request, request_len, &cursor, &path, &path_len);
        if (!is_path_well_formed ||
            !is_value_valid(request, request_len, &cursor) ||
            has_trailing_bytes(request_len, cursor)) {
            return write_error(request_id,
                               CONTROLSERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }

        return write_error(request_id,
                           CONTROLSERVICE_ERROR_UNKNOWN_PATH,
                           response,
                           response_capacity,
                           response_len);

    case CONTROLSERVICE_OP_CMD:
        is_path_well_formed = parse_path(request, request_len, &cursor, &path, &path_len);
        if (!is_path_well_formed) {
            return write_error(request_id,
                               CONTROLSERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }
        if (has_trailing_bytes(request_len, cursor) && !is_value_valid(request, request_len, &cursor)) {
            return write_error(request_id,
                               CONTROLSERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }
        if (has_trailing_bytes(request_len, cursor)) {
            return write_error(request_id,
                               CONTROLSERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }

        return write_error(request_id,
                           CONTROLSERVICE_ERROR_UNKNOWN_PATH,
                           response,
                           response_capacity,
                           response_len);

    default:
        return write_error(request_id,
                           CONTROLSERVICE_ERROR_UNKNOWN_OPERATION,
                           response,
                           response_capacity,
                           response_len);
    }
}

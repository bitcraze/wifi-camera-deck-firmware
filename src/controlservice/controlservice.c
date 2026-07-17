#include "controlservice.h"
#include "value.h"

#include <string.h>

static const uint8_t s_schema_modules_path[] = {
    'm', 'e', 't', 'a', '.', 's', 'c', 'h', 'e', 'm', 'a',
    '_', 'm', 'o', 'd', 'u', 'l', 'e', 's',
};

static bool is_lower(uint8_t ch)
{
    return ch >= (uint8_t)'a' && ch <= (uint8_t)'z';
}

static bool is_digit(uint8_t ch)
{
    return ch >= (uint8_t)'0' && ch <= (uint8_t)'9';
}

static bool is_segment_start(uint8_t ch)
{
    return is_lower(ch) || is_digit(ch);
}

static bool is_segment_body(uint8_t ch)
{
    return is_segment_start(ch) || ch == (uint8_t)'_';
}

static bool parse_path(const uint8_t *message,
                       uint16_t message_len,
                       uint16_t *offset,
                       const uint8_t **path,
                       uint8_t *path_len)
{
    bool segment_start = true;

    if (*offset >= message_len) {
        return false;
    }

    *path_len = message[*offset];
    *offset = (uint16_t)(*offset + 1u);
    if (*path_len == 0u || *path_len > message_len - *offset) {
        return false;
    }

    *path = &message[*offset];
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

    *offset = (uint16_t)(*offset + *path_len);
    return true;
}

static bool validate_value(const uint8_t *message, uint16_t message_len, uint16_t *offset)
{
    uint8_t type;
    uint8_t len;

    if ((uint16_t)(message_len - *offset) < 2u) {
        return false;
    }

    type = message[*offset];
    len = message[(uint16_t)(*offset + 1u)];
    *offset = (uint16_t)(*offset + 2u);
    if (len > message_len - *offset) {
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
            (message[*offset] != CONTROLSERVICE_VALUE_BOOL_FALSE &&
             message[*offset] != CONTROLSERVICE_VALUE_BOOL_TRUE)) {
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
            if (message[(uint16_t)(*offset + i)] == 0u) {
                return false;
            }
        }
        break;
    case CONTROLSERVICE_VALUE_TYPE_BYTES:
        break;
    default:
        return false;
    }

    *offset = (uint16_t)(*offset + len);
    return true;
}

static bool path_is_schema_modules(const uint8_t *path, uint8_t path_len)
{
    return path_len == sizeof(s_schema_modules_path) &&
           memcmp(path, s_schema_modules_path, sizeof(s_schema_modules_path)) == 0;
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
    uint16_t offset = 2u;
    const uint8_t *path = NULL;
    uint8_t path_len = 0u;
    uint8_t kind = 0u;
    uint8_t request_id = 0u;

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
        if (!parse_path(request, request_len, &offset, &path, &path_len) ||
            offset != request_len) {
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
        if (!parse_path(request, request_len, &offset, &path, &path_len) ||
            !validate_value(request, request_len, &offset) ||
            offset != request_len) {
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
        if (!parse_path(request, request_len, &offset, &path, &path_len)) {
            return write_error(request_id,
                               CONTROLSERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }
        if (offset < request_len && !validate_value(request, request_len, &offset)) {
            return write_error(request_id,
                               CONTROLSERVICE_ERROR_MALFORMED_MESSAGE,
                               response,
                               response_capacity,
                               response_len);
        }
        if (offset != request_len) {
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

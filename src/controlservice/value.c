#include "value.h"

#include <string.h>

static uint64_t read_le(const uint8_t *data, size_t len)
{
    uint64_t result = 0u;

    for (size_t i = 0u; i < len; i++) {
        result |= (uint64_t)data[i] << (8u * i);
    }
    return result;
}

static void write_le(uint8_t *data, size_t len, uint64_t value)
{
    for (size_t i = 0u; i < len; i++) {
        data[i] = (uint8_t)(value >> (8u * i));
    }
}

bool controlservice_decode_value(const uint8_t *msg, size_t msg_len,
                                 size_t *offset, controlservice_value_t *out)
{
    const uint8_t *data;
    uint8_t type;
    size_t len;

    if (msg_len - *offset < 2u) {
        return false;
    }

    type = msg[*offset];
    len = msg[*offset + 1u];
    *offset += 2u;
    if (len > msg_len - *offset) {
        return false;
    }
    data = &msg[*offset];

    memset(out, 0, sizeof(*out));
    out->type = type;

    switch (type) {
    case CONTROLSERVICE_VALUE_TYPE_NULL:
        if (len != 0u) {
            return false;
        }
        break;
    case CONTROLSERVICE_VALUE_TYPE_BOOL:
        if (len != 1u ||
            (data[0] != CONTROLSERVICE_VALUE_BOOL_FALSE &&
             data[0] != CONTROLSERVICE_VALUE_BOOL_TRUE)) {
            return false;
        }
        out->b = data[0] == CONTROLSERVICE_VALUE_BOOL_TRUE;
        break;
    case CONTROLSERVICE_VALUE_TYPE_U8:
        if (len != 1u) {
            return false;
        }
        out->u8 = data[0];
        break;
    case CONTROLSERVICE_VALUE_TYPE_I8:
        if (len != 1u) {
            return false;
        }
        out->i8 = (int8_t)data[0];
        break;
    case CONTROLSERVICE_VALUE_TYPE_U16:
        if (len != 2u) {
            return false;
        }
        out->u16 = (uint16_t)read_le(data, len);
        break;
    case CONTROLSERVICE_VALUE_TYPE_I16:
        if (len != 2u) {
            return false;
        }
        out->i16 = (int16_t)read_le(data, len);
        break;
    case CONTROLSERVICE_VALUE_TYPE_U32:
        if (len != 4u) {
            return false;
        }
        out->u32 = (uint32_t)read_le(data, len);
        break;
    case CONTROLSERVICE_VALUE_TYPE_I32:
        if (len != 4u) {
            return false;
        }
        out->i32 = (int32_t)read_le(data, len);
        break;
    case CONTROLSERVICE_VALUE_TYPE_U64:
        if (len != 8u) {
            return false;
        }
        out->u64 = read_le(data, len);
        break;
    case CONTROLSERVICE_VALUE_TYPE_I64:
        if (len != 8u) {
            return false;
        }
        out->i64 = (int64_t)read_le(data, len);
        break;
    case CONTROLSERVICE_VALUE_TYPE_STRING:
        if (memchr(data, 0, len) != NULL) {
            return false;
        }
        out->len = len;
        out->data = data;
        break;
    case CONTROLSERVICE_VALUE_TYPE_BYTES:
        out->len = len;
        out->data = data;
        break;
    default:
        return false;
    }

    *offset += len;
    return true;
}

bool controlservice_encode_value(const controlservice_value_t *value,
                                 uint8_t *buf, size_t capacity, size_t *len)
{
    uint64_t scalar = 0u;
    size_t data_len;

    switch (value->type) {
    case CONTROLSERVICE_VALUE_TYPE_BOOL:
        scalar = value->b ? CONTROLSERVICE_VALUE_BOOL_TRUE
                          : CONTROLSERVICE_VALUE_BOOL_FALSE;
        data_len = 1u;
        break;
    case CONTROLSERVICE_VALUE_TYPE_U8:
        scalar = value->u8;
        data_len = 1u;
        break;
    case CONTROLSERVICE_VALUE_TYPE_I8:
        scalar = (uint8_t)value->i8;
        data_len = 1u;
        break;
    case CONTROLSERVICE_VALUE_TYPE_U16:
        scalar = value->u16;
        data_len = 2u;
        break;
    case CONTROLSERVICE_VALUE_TYPE_I16:
        scalar = (uint16_t)value->i16;
        data_len = 2u;
        break;
    case CONTROLSERVICE_VALUE_TYPE_U32:
        scalar = value->u32;
        data_len = 4u;
        break;
    case CONTROLSERVICE_VALUE_TYPE_I32:
        scalar = (uint32_t)value->i32;
        data_len = 4u;
        break;
    case CONTROLSERVICE_VALUE_TYPE_U64:
        scalar = value->u64;
        data_len = 8u;
        break;
    case CONTROLSERVICE_VALUE_TYPE_I64:
        scalar = (uint64_t)value->i64;
        data_len = 8u;
        break;
    case CONTROLSERVICE_VALUE_TYPE_STRING:
    case CONTROLSERVICE_VALUE_TYPE_BYTES:
        data_len = value->len;
        if (data_len > UINT8_MAX) {
            return false;
        }
        if (data_len > 0u && value->data == NULL) {
            return false;
        }
        break;
    default:
        return false;
    }

    if (capacity < 2u + data_len) {
        return false;
    }

    buf[0] = value->type;
    buf[1] = (uint8_t)data_len;
    if (value->type == CONTROLSERVICE_VALUE_TYPE_STRING ||
        value->type == CONTROLSERVICE_VALUE_TYPE_BYTES) {
        if (data_len > 0u) {
            memcpy(&buf[2], value->data, data_len);
        }
    } else {
        write_le(&buf[2], data_len, scalar);
    }

    *len = 2u + data_len;
    return true;
}

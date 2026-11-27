/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#include "apiservice_value.h"

#include <string.h>

#define APISERVICE_BITS_PER_BYTE 8u

/* An encoded value starts with one type byte and one length byte. */
#define APISERVICE_VALUE_HEADER_SIZE 2u

/* Number of data bytes of an encoded value, by type. */
#define APISERVICE_VALUE_SIZE_BOOL 1u
#define APISERVICE_VALUE_SIZE_8_BIT 1u
#define APISERVICE_VALUE_SIZE_16_BIT 2u
#define APISERVICE_VALUE_SIZE_32_BIT 4u
#define APISERVICE_VALUE_SIZE_64_BIT 8u

static uint64_t read_le(const uint8_t *data, size_t len)
{
    uint64_t result = 0u;

    for (size_t i = 0u; i < len; i++) {
        result |= (uint64_t)data[i] << (APISERVICE_BITS_PER_BYTE * i);
    }
    return result;
}

static void write_le(uint8_t *data, size_t len, uint64_t value)
{
    for (size_t i = 0u; i < len; i++) {
        data[i] = (uint8_t)(value >> (APISERVICE_BITS_PER_BYTE * i));
    }
}

bool apiservice_string_is_valid(const uint8_t *data, size_t len)
{
    size_t i = 0u;

    if (len == 0u) {
        return true;
    }
    if (data == NULL) {
        return false;
    }

    while (i < len) {
        const uint8_t lead = data[i];
        /* Allowed range of the first continuation byte. The limits differ
         * from 0x80-0xbf for the leads that could otherwise encode an overlong
         * form, a surrogate or a code point above U+10FFFF. */
        uint8_t first_min = 0x80u;
        uint8_t first_max = 0xbfu;
        size_t continuation_len;

        if (lead == 0u) {
            return false;
        }
        if (lead < 0x80u) {
            i++;
            continue;
        }

        if (lead >= 0xc2u && lead <= 0xdfu) {
            continuation_len = 1u;
        } else if (lead >= 0xe0u && lead <= 0xefu) {
            continuation_len = 2u;
            if (lead == 0xe0u) {
                first_min = 0xa0u;
            } else if (lead == 0xedu) {
                first_max = 0x9fu;
            }
        } else if (lead >= 0xf0u && lead <= 0xf4u) {
            continuation_len = 3u;
            if (lead == 0xf0u) {
                first_min = 0x90u;
            } else if (lead == 0xf4u) {
                first_max = 0x8fu;
            }
        } else {
            return false;
        }

        if (continuation_len > len - i - 1u) {
            return false;
        }
        if (data[i + 1u] < first_min || data[i + 1u] > first_max) {
            return false;
        }
        for (size_t j = 2u; j <= continuation_len; j++) {
            if (data[i + j] < 0x80u || data[i + j] > 0xbfu) {
                return false;
            }
        }
        i += continuation_len + 1u;
    }
    return true;
}

bool apiservice_decode_value(const uint8_t *msg, size_t msg_len,
                                 size_t *offset, apiservice_value_t *out)
{
    const uint8_t *data;
    uint8_t type;
    size_t len;

    if (msg_len - *offset < APISERVICE_VALUE_HEADER_SIZE) {
        return false;
    }

    type = msg[*offset];
    len = msg[*offset + 1u];
    *offset += APISERVICE_VALUE_HEADER_SIZE;
    if (len > msg_len - *offset) {
        return false;
    }
    data = &msg[*offset];

    memset(out, 0, sizeof(*out));
    out->type = type;

    switch (type) {
    case APISERVICE_VALUE_TYPE_NULL:
        if (len != 0u) {
            return false;
        }
        break;
    case APISERVICE_VALUE_TYPE_BOOL:
        if (len != APISERVICE_VALUE_SIZE_BOOL ||
            (data[0] != APISERVICE_VALUE_BOOL_FALSE &&
             data[0] != APISERVICE_VALUE_BOOL_TRUE)) {
            return false;
        }
        out->b = data[0] == APISERVICE_VALUE_BOOL_TRUE;
        break;
    case APISERVICE_VALUE_TYPE_U8:
        if (len != APISERVICE_VALUE_SIZE_8_BIT) {
            return false;
        }
        out->u8 = data[0];
        break;
    case APISERVICE_VALUE_TYPE_I8:
        if (len != APISERVICE_VALUE_SIZE_8_BIT) {
            return false;
        }
        out->i8 = (int8_t)data[0];
        break;
    case APISERVICE_VALUE_TYPE_U16:
        if (len != APISERVICE_VALUE_SIZE_16_BIT) {
            return false;
        }
        out->u16 = (uint16_t)read_le(data, len);
        break;
    case APISERVICE_VALUE_TYPE_I16:
        if (len != APISERVICE_VALUE_SIZE_16_BIT) {
            return false;
        }
        out->i16 = (int16_t)read_le(data, len);
        break;
    case APISERVICE_VALUE_TYPE_U32:
        if (len != APISERVICE_VALUE_SIZE_32_BIT) {
            return false;
        }
        out->u32 = (uint32_t)read_le(data, len);
        break;
    case APISERVICE_VALUE_TYPE_I32:
        if (len != APISERVICE_VALUE_SIZE_32_BIT) {
            return false;
        }
        out->i32 = (int32_t)read_le(data, len);
        break;
    case APISERVICE_VALUE_TYPE_U64:
        if (len != APISERVICE_VALUE_SIZE_64_BIT) {
            return false;
        }
        out->u64 = read_le(data, len);
        break;
    case APISERVICE_VALUE_TYPE_I64:
        if (len != APISERVICE_VALUE_SIZE_64_BIT) {
            return false;
        }
        out->i64 = (int64_t)read_le(data, len);
        break;
    case APISERVICE_VALUE_TYPE_STRING:
        if (!apiservice_string_is_valid(data, len)) {
            return false;
        }
        out->len = len;
        out->data = data;
        break;
    case APISERVICE_VALUE_TYPE_BYTES:
        out->len = len;
        out->data = data;
        break;
    default:
        return false;
    }

    *offset += len;
    return true;
}

bool apiservice_encode_value(const apiservice_value_t *value,
                                 uint8_t *buf, size_t capacity, size_t *len)
{
    uint64_t scalar = 0u;
    size_t data_len;

    switch (value->type) {
    case APISERVICE_VALUE_TYPE_NULL:
        data_len = 0u;
        break;
    case APISERVICE_VALUE_TYPE_BOOL:
        scalar = value->b ? APISERVICE_VALUE_BOOL_TRUE
                          : APISERVICE_VALUE_BOOL_FALSE;
        data_len = APISERVICE_VALUE_SIZE_BOOL;
        break;
    case APISERVICE_VALUE_TYPE_U8:
        scalar = value->u8;
        data_len = APISERVICE_VALUE_SIZE_8_BIT;
        break;
    case APISERVICE_VALUE_TYPE_I8:
        scalar = (uint8_t)value->i8;
        data_len = APISERVICE_VALUE_SIZE_8_BIT;
        break;
    case APISERVICE_VALUE_TYPE_U16:
        scalar = value->u16;
        data_len = APISERVICE_VALUE_SIZE_16_BIT;
        break;
    case APISERVICE_VALUE_TYPE_I16:
        scalar = (uint16_t)value->i16;
        data_len = APISERVICE_VALUE_SIZE_16_BIT;
        break;
    case APISERVICE_VALUE_TYPE_U32:
        scalar = value->u32;
        data_len = APISERVICE_VALUE_SIZE_32_BIT;
        break;
    case APISERVICE_VALUE_TYPE_I32:
        scalar = (uint32_t)value->i32;
        data_len = APISERVICE_VALUE_SIZE_32_BIT;
        break;
    case APISERVICE_VALUE_TYPE_U64:
        scalar = value->u64;
        data_len = APISERVICE_VALUE_SIZE_64_BIT;
        break;
    case APISERVICE_VALUE_TYPE_I64:
        scalar = (uint64_t)value->i64;
        data_len = APISERVICE_VALUE_SIZE_64_BIT;
        break;
    case APISERVICE_VALUE_TYPE_STRING:
    case APISERVICE_VALUE_TYPE_BYTES:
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

    if (capacity < APISERVICE_VALUE_HEADER_SIZE + data_len) {
        return false;
    }
    if (value->type == APISERVICE_VALUE_TYPE_STRING &&
        !apiservice_string_is_valid(value->data, data_len)) {
        return false;
    }

    buf[0] = value->type;
    buf[1] = (uint8_t)data_len;
    if (value->type == APISERVICE_VALUE_TYPE_STRING ||
        value->type == APISERVICE_VALUE_TYPE_BYTES) {
        if (data_len > 0u) {
            memcpy(&buf[APISERVICE_VALUE_HEADER_SIZE], value->data,
                   data_len);
        }
    } else {
        write_le(&buf[APISERVICE_VALUE_HEADER_SIZE], data_len, scalar);
    }

    *len = APISERVICE_VALUE_HEADER_SIZE + data_len;
    return true;
}

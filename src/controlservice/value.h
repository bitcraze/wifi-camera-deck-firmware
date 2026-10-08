#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CONTROLSERVICE_VALUE_TYPE_NULL 0x00u
#define CONTROLSERVICE_VALUE_TYPE_BOOL 0x01u

#define CONTROLSERVICE_VALUE_TYPE_U8 0x10u
#define CONTROLSERVICE_VALUE_TYPE_I8 0x11u
#define CONTROLSERVICE_VALUE_TYPE_U16 0x12u
#define CONTROLSERVICE_VALUE_TYPE_I16 0x13u
#define CONTROLSERVICE_VALUE_TYPE_U32 0x14u
#define CONTROLSERVICE_VALUE_TYPE_I32 0x15u
#define CONTROLSERVICE_VALUE_TYPE_U64 0x16u
#define CONTROLSERVICE_VALUE_TYPE_I64 0x17u

#define CONTROLSERVICE_VALUE_TYPE_STRING 0x20u
#define CONTROLSERVICE_VALUE_TYPE_BYTES 0x21u

#define CONTROLSERVICE_VALUE_BOOL_FALSE 0x00u
#define CONTROLSERVICE_VALUE_BOOL_TRUE 0x01u

typedef struct {
    uint8_t type;
    size_t len;              // for string and bytes
    union {
        bool b;
        uint8_t u8;   int8_t i8;
        uint16_t u16; int16_t i16;
        uint32_t u32; int32_t i32;
        uint64_t u64; int64_t i64;
        const uint8_t *data; // string and bytes; SET: points into the message
    };
} controlservice_value_t;

/**
 * @brief Decode a type-length-value encoded value at *offset in msg.
 *
 * The encoding is one type byte, one length byte, then that many data bytes.
 * The length must match the type: 0 for null, 1 for bool (false or true
 * only), u8 and i8, 2 for u16 and i16, 4 for u32 and i32, and 8 for u64 and
 * i64. Integers are little-endian. String data may be any length but must not
 * contain NUL bytes. Bytes data may be any length and content.
 *
 * @param msg     Buffer holding the encoded message.
 * @param msg_len Total length of msg in bytes.
 * @param offset  In: offset of the type byte (must be <= msg_len).
 *                Out: offset just past the data on success; may be partially
 *                advanced on failure.
 * @param out     Out: the decoded value. For string and bytes, data points
 *                into msg.
 *
 * @return true if a well-formed value was found, false if the message is
 *         truncated, the type is unknown, or the length or data is invalid
 *         for the type.
 */
bool controlservice_decode_value(const uint8_t *msg, size_t msg_len,
                                 size_t *offset, controlservice_value_t *out);

/**
 * @brief Encode value as a type-length-value at the start of buf.
 *
 * @param value    The value to encode. Null is not encoded.
 * @param buf      Buffer to write to.
 * @param capacity Size of buf in bytes.
 * @param len      Out: number of bytes written on success.
 *
 * @return true if the value was written, false if it does not fit in buf,
 *         its type cannot be encoded, or its string or bytes data is longer
 *         than the one-byte length field allows.
 */
bool controlservice_encode_value(const controlservice_value_t *value,
                                 uint8_t *buf, size_t capacity, size_t *len);

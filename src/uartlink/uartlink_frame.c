#include "uartlink_frame.h"

#include <string.h>

#include "uartlink_crc.h"

static void write_le16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & 0xFFu);
    out[1] = (uint8_t)((value >> 8) & 0xFFu);
}

static uint16_t read_le16(const uint8_t *in)
{
    return (uint16_t)((uint16_t)in[0] | ((uint16_t)in[1] << 8));
}

static uint16_t parser_service_payload_limit(const uartlink_frame_parser_t *parser)
{
    return parser->max_payload_len;
}

static void parser_reset(uartlink_frame_parser_t *parser)
{
    parser->state = UARTLINK_PARSE_WAIT_MAGIC0;
    parser->header_index = 0;
    parser->service = 0;
    parser->payload_len = 0;
    parser->payload_index = 0;
    parser->crc_bytes[0] = 0;
    parser->crc_bytes[1] = 0;
}

static void parser_reset_after_error(uartlink_frame_parser_t *parser,
                                     const uint8_t *suffix,
                                     size_t suffix_len)
{
    parser_reset(parser);
    if (suffix_len >= 2u &&
        suffix[suffix_len - 2u] == UARTLINK_MAGIC0 &&
        suffix[suffix_len - 1u] == UARTLINK_MAGIC1) {
        parser->state = UARTLINK_PARSE_VERSION;
    } else if (suffix_len >= 1u && suffix[suffix_len - 1u] == UARTLINK_MAGIC0) {
        parser->state = UARTLINK_PARSE_WAIT_MAGIC1;
    }
}

static int32_t parser_finish_frame(uartlink_frame_parser_t *parser,
                                   uartlink_frame_t *out_frame,
                                   bool *out_frame_ready)
{
    const uint16_t expected_crc = read_le16(parser->crc_bytes);
    uint16_t actual_crc = uartlink_begin_crc16();
    actual_crc = uartlink_update_crc16(actual_crc,
                                      parser->header_after_magic,
                                      sizeof(parser->header_after_magic));
    actual_crc = uartlink_update_crc16(actual_crc,
                                      parser->payload,
                                      parser->payload_len);

    if (actual_crc != expected_crc) {
        const uint8_t crc_suffix[] = {
            parser->crc_bytes[0],
            parser->crc_bytes[1]
        };
        parser->rx_crc_errors++;
        parser_reset_after_error(parser, crc_suffix, sizeof(crc_suffix));
        return UARTLINK_ERR_BAD_CRC;
    }

    out_frame->service = parser->service;
    out_frame->payload_len = parser->payload_len;
    if (parser->payload_len > 0u) {
        memcpy(out_frame->payload, parser->payload, parser->payload_len);
    }

    *out_frame_ready = true;
    parser_reset(parser);
    return UARTLINK_OK;
}

int32_t uartlink_encode_frame(uint8_t service,
                              const uint8_t *payload,
                              uint16_t payload_len,
                              uint8_t *out,
                              size_t out_capacity,
                              size_t *out_len)
{
    if (out_len == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    *out_len = 0;

    if (out == NULL || (payload_len > 0u && payload == NULL)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    if (payload_len > UARTLINK_NORMAL_MAX_PAYLOAD) {
        return UARTLINK_ERR_PAYLOAD_TOO_LONG;
    }

    const size_t required = UARTLINK_FRAME_OVERHEAD + (size_t)payload_len;
    if (out_capacity < required) {
        return UARTLINK_ERR_BUFFER_TOO_SMALL;
    }

    out[0] = UARTLINK_MAGIC0;
    out[1] = UARTLINK_MAGIC1;
    out[2] = UARTLINK_FRAME_VERSION;
    out[3] = service;
    write_le16(&out[4], payload_len);

    if (payload_len > 0u) {
        memcpy(&out[UARTLINK_FRAME_HEADER_SIZE], payload, payload_len);
    }

    const uint16_t crc = uartlink_calculate_crc16(&out[2], 4u + (size_t)payload_len);
    write_le16(&out[UARTLINK_FRAME_HEADER_SIZE + payload_len], crc);

    *out_len = required;
    return UARTLINK_OK;
}

void uartlink_init_frame_parser(uartlink_frame_parser_t *parser, uint16_t max_payload_len)
{
    if (parser == NULL) {
        return;
    }

    parser->max_payload_len = max_payload_len;
    parser->rx_crc_errors = 0;
    parser->rx_length_errors = 0;
    parser->rx_version_errors = 0;
    parser->rx_resyncs = 0;
    parser_reset(parser);
}

int32_t uartlink_feed_frame_parser(uartlink_frame_parser_t *parser,
                                   uint8_t byte,
                                   uartlink_frame_t *out_frame,
                                   bool *out_frame_ready)
{
    if (parser == NULL || out_frame == NULL || out_frame_ready == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    *out_frame_ready = false;

    switch (parser->state) {
    case UARTLINK_PARSE_WAIT_MAGIC0:
        if (byte == UARTLINK_MAGIC0) {
            parser->state = UARTLINK_PARSE_WAIT_MAGIC1;
        } else {
            parser->rx_resyncs++;
        }
        return UARTLINK_OK;

    case UARTLINK_PARSE_WAIT_MAGIC1:
        if (byte == UARTLINK_MAGIC1) {
            parser->state = UARTLINK_PARSE_VERSION;
            parser->header_index = 0;
        } else if (byte == UARTLINK_MAGIC0) {
            parser->rx_resyncs++;
            parser->state = UARTLINK_PARSE_WAIT_MAGIC1;
        } else {
            parser->rx_resyncs++;
            parser_reset(parser);
        }
        return UARTLINK_OK;

    case UARTLINK_PARSE_VERSION:
        parser->header_after_magic[0] = byte;
        parser->header_index = 1;
        if (byte != UARTLINK_FRAME_VERSION) {
            parser->rx_version_errors++;
            parser_reset_after_error(parser, &byte, 1u);
            return UARTLINK_ERR_BAD_VERSION;
        }
        parser->state = UARTLINK_PARSE_SERVICE;
        return UARTLINK_OK;

    case UARTLINK_PARSE_SERVICE:
        parser->service = byte;
        parser->header_after_magic[1] = byte;
        parser->header_index = 2;
        parser->state = UARTLINK_PARSE_LEN0;
        return UARTLINK_OK;

    case UARTLINK_PARSE_LEN0:
        parser->header_after_magic[2] = byte;
        parser->header_index = 3;
        parser->payload_len = byte;
        parser->state = UARTLINK_PARSE_LEN1;
        return UARTLINK_OK;

    case UARTLINK_PARSE_LEN1: {
        parser->header_after_magic[3] = byte;
        parser->header_index = 4;
        parser->payload_len |= (uint16_t)byte << 8;
        const uint16_t service_payload_limit = parser_service_payload_limit(parser);
        if (parser->payload_len > service_payload_limit ||
            parser->payload_len > UARTLINK_NORMAL_MAX_PAYLOAD) {
            const uint8_t length_suffix[] = {
                parser->header_after_magic[2],
                parser->header_after_magic[3]
            };
            parser->rx_length_errors++;
            parser_reset_after_error(parser, length_suffix, sizeof(length_suffix));
            return UARTLINK_ERR_BAD_LENGTH;
        }
        parser->payload_index = 0;
        parser->state = (parser->payload_len == 0u) ?
                        UARTLINK_PARSE_CRC0 :
                        UARTLINK_PARSE_PAYLOAD;
        return UARTLINK_OK;
    }

    case UARTLINK_PARSE_PAYLOAD:
        parser->payload[parser->payload_index++] = byte;
        if (parser->payload_index >= parser->payload_len) {
            parser->state = UARTLINK_PARSE_CRC0;
        }
        return UARTLINK_OK;

    case UARTLINK_PARSE_CRC0:
        parser->crc_bytes[0] = byte;
        parser->state = UARTLINK_PARSE_CRC1;
        return UARTLINK_OK;

    case UARTLINK_PARSE_CRC1:
        parser->crc_bytes[1] = byte;
        return parser_finish_frame(parser, out_frame, out_frame_ready);

    default:
        parser_reset(parser);
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
}

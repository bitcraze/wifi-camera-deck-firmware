#pragma once

#include "uartlink.h"
#include "uartlink_result.h"

#define UARTLINK_MAGIC0 0xBCu
#define UARTLINK_MAGIC1 0xCDu
#define UARTLINK_FRAME_VERSION UARTLINK_BOOTSTRAP_FRAME_VERSION

typedef struct uartlink_frame_t {
    uint8_t service;
    uint16_t payload_len;
    uint8_t payload[UARTLINK_NORMAL_MAX_PAYLOAD];
} uartlink_frame_t;

typedef enum uartlink_parse_state_t {
    UARTLINK_PARSE_WAIT_MAGIC0,
    UARTLINK_PARSE_WAIT_MAGIC1,
    UARTLINK_PARSE_VERSION,
    UARTLINK_PARSE_SERVICE,
    UARTLINK_PARSE_LEN0,
    UARTLINK_PARSE_LEN1,
    UARTLINK_PARSE_PAYLOAD,
    UARTLINK_PARSE_CRC0,
    UARTLINK_PARSE_CRC1
} uartlink_parse_state_t;

typedef struct uartlink_frame_parser_t {
    uartlink_parse_state_t state;
    uint16_t max_payload_len;
    uint8_t header_after_magic[4];
    uint8_t header_index;
    uint8_t service;
    uint16_t payload_len;
    uint16_t payload_index;
    uint8_t payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint8_t crc_bytes[2];
    uint16_t rx_crc_errors;
    uint16_t rx_length_errors;
    uint16_t rx_version_errors;
    uint16_t rx_resyncs;
} uartlink_frame_parser_t;

int32_t uartlink_encode_frame(uint8_t service,
                              const uint8_t *payload,
                              uint16_t payload_len,
                              uint8_t *out,
                              size_t out_capacity,
                              size_t *out_len);

void uartlink_init_frame_parser(uartlink_frame_parser_t *parser, uint16_t max_payload_len);

int32_t uartlink_feed_frame_parser(uartlink_frame_parser_t *parser,
                                   uint8_t byte,
                                   uartlink_frame_t *out_frame,
                                   bool *out_frame_ready);

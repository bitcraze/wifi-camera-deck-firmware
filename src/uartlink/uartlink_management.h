#pragma once

#include <stddef.h>
#include <stdint.h>

#include "uartlink.h"

typedef enum uartlink_link_op_t {
    UARTLINK_LINK_OP_ESTABLISH = 0x01,
    UARTLINK_LINK_OP_ESTABLISH_REPLY = 0x02,
    UARTLINK_LINK_OP_GET_SERVICE_COUNT = 0x03,
    UARTLINK_LINK_OP_SERVICE_COUNT = 0x04,
    UARTLINK_LINK_OP_GET_SERVICE_DESCRIPTOR = 0x05,
    UARTLINK_LINK_OP_SERVICE_DESCRIPTOR = 0x06,
    UARTLINK_LINK_OP_BOOT_NOTICE = 0x07,
    UARTLINK_LINK_OP_CREDIT_UPDATE = 0x08
} uartlink_link_op_t;

typedef enum uartlink_establish_status_t {
    UARTLINK_ESTABLISH_ACCEPTED = 0x00,
    UARTLINK_ESTABLISH_MTU_TOO_SMALL = 0x01,
    UARTLINK_ESTABLISH_NO_COMMON_LINK_VERSION = 0x02
} uartlink_establish_status_t;

typedef struct uartlink_establish_t {
    uint8_t min_link_version;
    uint8_t max_link_version;
    uint16_t max_link_mtu;
} uartlink_establish_t;

typedef struct uartlink_credit_update_t {
    uint8_t service_id;
    uint8_t available_credit;
} uartlink_credit_update_t;

typedef struct uartlink_link_management_message_t {
    uartlink_link_op_t op;
    uint8_t transaction_id;
    union {
        uartlink_establish_t establish;
        uint8_t descriptor_ordinal;
        uartlink_credit_update_t credit_update;
    } body;
} uartlink_link_management_message_t;

int32_t uartlink_encode_establish_reply(uint8_t transaction_id,
                                        uint8_t status,
                                        uint8_t link_version,
                                        uint16_t link_mtu,
                                        uint8_t *out,
                                        size_t out_capacity,
                                        size_t *out_len);
int32_t uartlink_encode_service_count(uint8_t transaction_id,
                                      uint8_t service_count,
                                      const uint8_t *tlvs,
                                      size_t tlvs_len,
                                      uint16_t selected_mtu,
                                      uint8_t *out,
                                      size_t out_capacity,
                                      size_t *out_len);
int32_t uartlink_encode_service_descriptor(uint8_t transaction_id,
                                           uint8_t ordinal,
                                           const uartlink_service_descriptor_t *descriptor,
                                           uint8_t *out,
                                           size_t out_capacity,
                                           size_t *out_len);
int32_t uartlink_encode_credit_update(uint8_t service_id,
                                      uint8_t available_credit,
                                      uint8_t *out,
                                      size_t out_capacity,
                                      size_t *out_len);
int32_t uartlink_encode_empty_management(uartlink_link_op_t op,
                                         uint8_t transaction_id,
                                         uint8_t *out,
                                         size_t out_capacity,
                                         size_t *out_len);
int32_t uartlink_decode_management(const uint8_t *payload,
                                   uint16_t payload_len,
                                   uartlink_link_management_message_t *out);

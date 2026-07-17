#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "uartlink.h"
#include "uartlink_frame.h"

typedef struct uartlink_management_tx_slot_t {
    size_t len;
    bool acknowledged_reply;
    uint8_t buffer[UARTLINK_FRAME_MAX_ENCODED_SIZE];
} uartlink_management_tx_slot_t;

typedef struct uartlink_link_endpoint_impl_t {
    uint32_t init_magic;
    uartlink_link_state_t state;
    uartlink_frame_parser_t parser;
    uartlink_link_counters_t counters;
    uint8_t active_link_version;
    uint16_t negotiated_payload;
    uint16_t session_generation;
    uint8_t min_link_version;
    uint8_t max_link_version;
    uint16_t target_link_mtu;
    const uartlink_service_descriptor_t *catalog;
    uartlink_service_state_t *service_states;
    uint8_t service_count;
    uint8_t tx_buffer[UARTLINK_FRAME_MAX_ENCODED_SIZE];
    size_t tx_len;
    uint8_t tx_service;
    bool tx_pending;
    uartlink_management_tx_slot_t management_tx[UARTLINK_LINK_MANAGEMENT_RESERVE];
    uint8_t management_tx_head;
    uint8_t management_tx_count;
    bool acknowledged_reply_pending;
    bool tx_take_pending;
    bool tx_take_is_management;
} uartlink_link_endpoint_impl_t;

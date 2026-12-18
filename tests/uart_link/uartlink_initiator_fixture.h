#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "uartlink.h"
#include "uartlink_frame.h"

#define UARTLINK_FIXTURE_MAX_SERVICES 32u

typedef enum uartlink_fixture_pending_t {
    UARTLINK_FIXTURE_PENDING_NONE,
    UARTLINK_FIXTURE_PENDING_ESTABLISH,
    UARTLINK_FIXTURE_PENDING_SERVICE_COUNT,
    UARTLINK_FIXTURE_PENDING_SERVICE_DESCRIPTOR
} uartlink_fixture_pending_t;

typedef struct uartlink_fixture_binding_t {
    bool used;
    uint8_t handle;
    uint8_t tx_credit;
    uint8_t rx_credit;
} uartlink_fixture_binding_t;

typedef struct uartlink_initiator_fixture_t {
    uartlink_frame_parser_t parser;
    bool active;
    bool faulted;
    uint8_t active_link_version;
    uint16_t negotiated_payload;
    uint8_t next_transaction_id;
    uint8_t pending_transaction_id;
    uartlink_fixture_pending_t pending;
    uint8_t pending_descriptor_ordinal;
    uint8_t offered_min_version;
    uint8_t offered_max_version;
    uint16_t offered_max_mtu;
    uint8_t last_establish_status;
    uint8_t last_reported_version;
    uint16_t last_reported_mtu;
    bool service_count_known;
    uint8_t service_count;
    bool descriptor_present[UARTLINK_FIXTURE_MAX_SERVICES];
    uartlink_service_descriptor_t descriptors[UARTLINK_FIXTURE_MAX_SERVICES];
    uartlink_fixture_binding_t bindings[UARTLINK_FIXTURE_MAX_SERVICES];
    uint8_t pending_tx_credit[256u];
    bool rx_pending;
    uint8_t rx_service;
    uint16_t rx_payload_len;
    uint8_t rx_payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint32_t boot_notices;
} uartlink_initiator_fixture_t;

void uartlink_initiator_fixture_init(uartlink_initiator_fixture_t *fixture);
bool uartlink_initiator_fixture_bind_service(uartlink_initiator_fixture_t *fixture,
                                             uint8_t handle);
int uartlink_initiator_fixture_make_establish(
    uartlink_initiator_fixture_t *fixture,
    uint8_t *out, size_t out_capacity, size_t *out_len);
int uartlink_initiator_fixture_make_establish_with(
    uartlink_initiator_fixture_t *fixture,
    uint8_t min_link_version, uint8_t max_link_version, uint16_t max_link_mtu,
    uint8_t *out, size_t out_capacity, size_t *out_len);
int uartlink_initiator_fixture_make_get_service_count(
    uartlink_initiator_fixture_t *fixture,
    uint8_t *out, size_t out_capacity, size_t *out_len);
int uartlink_initiator_fixture_make_get_service_descriptor(
    uartlink_initiator_fixture_t *fixture, uint8_t ordinal,
    uint8_t *out, size_t out_capacity, size_t *out_len);
int uartlink_initiator_fixture_make_credit_update(
    uartlink_initiator_fixture_t *fixture, uint8_t service, uint8_t available_credit,
    uint8_t *out, size_t out_capacity, size_t *out_len);
int uartlink_initiator_fixture_make_normal_frame(
    uartlink_initiator_fixture_t *fixture, uint8_t service,
    const uint8_t *payload, uint16_t payload_len,
    uint8_t *out, size_t out_capacity, size_t *out_len);
int uartlink_initiator_fixture_receive_byte(uartlink_initiator_fixture_t *fixture,
                                            uint8_t byte);
uint8_t uartlink_initiator_fixture_get_tx_credit(
    const uartlink_initiator_fixture_t *fixture, uint8_t service);
bool uartlink_initiator_fixture_take_rx(
    uartlink_initiator_fixture_t *fixture, uint8_t *service,
    uint8_t *out, size_t out_capacity, uint16_t *out_len);

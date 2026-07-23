#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "uartlink_result.h"

#define UARTLINK_SERVICE_LINK_MANAGEMENT 0u

#define UARTLINK_BOOTSTRAP_FRAME_VERSION 1u
#define UARTLINK_BOOTSTRAP_PAYLOAD_MTU 8u
#define UARTLINK_LINK_VERSION_1 1u
#define UARTLINK_LINK_V1_MIN_MTU 31u
#define UARTLINK_LINK_MAX_MTU UINT16_MAX

/* This implementation is intentionally bounded; the v1 wire format allows 65535. */
#define UARTLINK_NORMAL_MAX_PAYLOAD 256u
#define UARTLINK_FRAME_HEADER_SIZE 6u
#define UARTLINK_FRAME_CRC_SIZE 2u
#define UARTLINK_FRAME_OVERHEAD (UARTLINK_FRAME_HEADER_SIZE + UARTLINK_FRAME_CRC_SIZE)
#define UARTLINK_FRAME_MAX_ENCODED_SIZE (UARTLINK_FRAME_OVERHEAD + UARTLINK_NORMAL_MAX_PAYLOAD)
#define UARTLINK_SERVICE_CONTRACT_ID_MAX_LEN 24u
#define UARTLINK_LINK_MANAGEMENT_RESERVE 2u
#define UARTLINK_LINK_ENDPOINT_STORAGE_SIZE 2048u

typedef enum uartlink_link_state_t {
    UARTLINK_LINK_INACTIVE,
    UARTLINK_LINK_ACTIVE,
    UARTLINK_LINK_FAULT
} uartlink_link_state_t;

typedef struct uartlink_service_descriptor_t {
    uint8_t handle;
    uint8_t major;
    uint8_t minor;
    uint8_t contract_id_len;
    uint8_t contract_id[UARTLINK_SERVICE_CONTRACT_ID_MAX_LEN];
} uartlink_service_descriptor_t;

typedef enum uartlink_rx_action_t {
    UARTLINK_RX_RELEASE,
    UARTLINK_RX_RETAIN,
} uartlink_rx_action_t;

/*
 * Runs synchronously in the caller of uartlink_receive_byte() after a complete
 * packet has passed framing, Link-state, service, and RX-credit validation.
 * The payload is borrowed until return and the callback must not block.
 */
typedef uartlink_rx_action_t (*uartlink_rx_callback_t)(
    void *context,
    const uint8_t *payload,
    uint16_t payload_len);

/*
 * Mutable state for exactly one catalog entry. The caller owns this storage
 * for as long as the endpoint exists; uartlink_target_init() initializes it.
 */
typedef struct uartlink_service_state_t {
    uint8_t tx_credit;
    uint8_t rx_advertised_credit;
    bool rx_pending;
    bool rx_credit_update_pending;
    uint16_t rx_payload_len;
    uint8_t rx_payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    uartlink_rx_callback_t rx_callback;
    void *rx_context;
} uartlink_service_state_t;

typedef struct uartlink_target_config_t {
    uint8_t min_link_version;
    uint8_t max_link_version;
    uint16_t link_mtu;
    const uartlink_service_descriptor_t *catalog;
    uartlink_service_state_t *service_states;
    uint8_t service_count;
} uartlink_target_config_t;

typedef struct uartlink_link_counters_t {
    uint16_t rx_frames;
    uint16_t tx_frames;
    uint16_t rx_crc_errors;
    uint16_t rx_length_errors;
    uint16_t rx_version_errors;
    uint16_t rx_unknown_service_errors;
    uint16_t rx_malformed_management_errors;
    uint16_t rx_resyncs;
    uint16_t link_faults;
    uint16_t credit_updates_tx;
    uint16_t credit_updates_rx;
} uartlink_link_counters_t;

typedef enum uartlink_tx_kind_t {
    UARTLINK_TX_KIND_NONE,
    UARTLINK_TX_KIND_LINK_MANAGEMENT,
    UARTLINK_TX_KIND_NORMAL_SERVICE
} uartlink_tx_kind_t;

typedef struct uartlink_tx_info_t {
    uartlink_tx_kind_t kind;
    uint8_t service;
} uartlink_tx_info_t;

typedef union uartlink_link_endpoint_t {
    uint64_t align;
    uint8_t storage[UARTLINK_LINK_ENDPOINT_STORAGE_SIZE];
} uartlink_link_endpoint_t;

/* The catalog and state arrays are borrowed for the endpoint's full lifetime. */
int32_t uartlink_target_init(uartlink_link_endpoint_t *endpoint,
                             const uartlink_target_config_t *config);

/* Registers one synchronous, nonblocking RX callback while the Link is Inactive. */
int32_t uartlink_set_rx_callback(uartlink_link_endpoint_t *endpoint,
                                 uint8_t service,
                                 uartlink_rx_callback_t callback,
                                 void *context);

uartlink_link_state_t uartlink_get_state(const uartlink_link_endpoint_t *endpoint);
uint8_t uartlink_get_active_link_version(const uartlink_link_endpoint_t *endpoint);
uint16_t uartlink_get_negotiated_payload(const uartlink_link_endpoint_t *endpoint);
uint16_t uartlink_get_session_generation(const uartlink_link_endpoint_t *endpoint);
const uartlink_link_counters_t *uartlink_get_counters(const uartlink_link_endpoint_t *endpoint);

int32_t uartlink_send_normal_frame(uartlink_link_endpoint_t *endpoint,
                                   uint8_t service,
                                   const uint8_t *payload,
                                   uint16_t payload_len);
int32_t uartlink_send_credit_update(uartlink_link_endpoint_t *endpoint,
                                    uint8_t service,
                                    uint8_t available_credit);
int32_t uartlink_release_rx_slot(uartlink_link_endpoint_t *endpoint,
                                 uint8_t service);
int32_t uartlink_send_boot_notice(uartlink_link_endpoint_t *endpoint);
uint8_t uartlink_get_tx_credit(const uartlink_link_endpoint_t *endpoint,
                               uint8_t service);
uint8_t uartlink_get_rx_advertised_credit(const uartlink_link_endpoint_t *endpoint,
                                          uint8_t service);
int32_t uartlink_take_rx(uartlink_link_endpoint_t *endpoint,
                         uint8_t *service,
                         uint8_t *out,
                         size_t out_capacity,
                         uint16_t *out_len);
int32_t uartlink_receive_byte(uartlink_link_endpoint_t *endpoint, uint8_t byte);
int32_t uartlink_take_tx(uartlink_link_endpoint_t *endpoint,
                         uint8_t *out,
                         size_t out_capacity,
                         size_t *out_len,
                         uartlink_tx_info_t *out_info);
int32_t uartlink_ack_tx(uartlink_link_endpoint_t *endpoint);

/*
 * Cancels one taken normal-service packet which was not accepted by the
 * transport. Restores its Frame-Slot Credit. Management packets cannot be
 * cancelled and remain pending until accepted.
 */
int32_t uartlink_cancel_normal_tx(uartlink_link_endpoint_t *endpoint);
void uartlink_force_fault(uartlink_link_endpoint_t *endpoint);

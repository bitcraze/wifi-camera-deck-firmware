#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "uartlink.h"

typedef bool (*uartruntime_read_byte_fn)(void *context, uint8_t *byte);
/*
 * true means the complete unit finished local UART transmission. false means
 * the outcome is unknown; the runtime faults the Link and never retries it.
 */
typedef bool (*uartruntime_write_bytes_fn)(void *context,
                                           const uint8_t *bytes,
                                           size_t length);
typedef uint32_t (*uartruntime_get_rx_overflows_fn)(void *context);
/* Cumulative asynchronous UART TX-fault indications from the ISR owner. */
typedef uint32_t (*uartruntime_get_tx_faults_fn)(void *context);

typedef struct uartruntime_io_t {
    uartruntime_read_byte_fn read_byte;
    uartruntime_write_bytes_fn write_bytes;
    uartruntime_get_rx_overflows_fn get_rx_overflows;
    uartruntime_get_tx_faults_fn get_tx_faults;
    void *context;
} uartruntime_io_t;

typedef struct uartruntime_core_t {
    uartlink_link_endpoint_t endpoint;
    uartlink_service_state_t service_states[1u];
    uartruntime_io_t io;
    uint32_t rx_bytes;
    uint32_t tx_bytes;
    uint32_t write_failures;
    uint32_t rx_overflows;
    uint32_t observed_tx_faults;
    uint32_t control_credit_open_attempts;
    uint32_t control_credit_open_successes;
    uint32_t control_credit_open_failures;
    uint8_t pending_control_response[UARTLINK_NORMAL_MAX_PAYLOAD];
    uint16_t pending_control_response_len;
    bool control_response_pending;
    bool control_response_waiting_for_tx_ack;
    bool control_credit_replenish_pending;
    uint16_t observed_link_session_generation;
    bool rx_overflow_fault_pending;
} uartruntime_core_t;

int32_t uartruntime_core_init(uartruntime_core_t *runtime,
                              const uartruntime_io_t *io);

void uartruntime_core_step(uartruntime_core_t *runtime);

uartlink_link_state_t uartruntime_core_get_state(
    const uartruntime_core_t *runtime);

const uartlink_link_counters_t *uartruntime_core_get_counters(
    const uartruntime_core_t *runtime);

uint32_t uartruntime_core_get_rx_bytes(
    const uartruntime_core_t *runtime);

uint32_t uartruntime_core_get_tx_bytes(
    const uartruntime_core_t *runtime);

uint32_t uartruntime_core_get_write_failures(
    const uartruntime_core_t *runtime);

uint32_t uartruntime_core_get_rx_overflows(
    const uartruntime_core_t *runtime);

uint32_t uartruntime_core_get_control_credit_open_attempts(
    const uartruntime_core_t *runtime);

uint32_t uartruntime_core_get_control_credit_open_successes(
    const uartruntime_core_t *runtime);

uint32_t uartruntime_core_get_control_credit_open_failures(
    const uartruntime_core_t *runtime);

uint8_t uartruntime_core_get_control_rx_advertised_credit(
    const uartruntime_core_t *runtime);

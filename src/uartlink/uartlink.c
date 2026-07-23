#include "uartlink.h"

#include <string.h>

#include "uartlink_internal.h"
#include "uartlink_management.h"

#define UARTLINK_TARGET_INIT_MAGIC 0x54415247u

typedef char uartlink_endpoint_storage_size_check[
    (sizeof(uartlink_link_endpoint_impl_t) <= UARTLINK_LINK_ENDPOINT_STORAGE_SIZE) ? 1 : -1];
typedef char uartlink_endpoint_storage_alignment_check[
    (_Alignof(uartlink_link_endpoint_t) >= _Alignof(uartlink_link_endpoint_impl_t)) ? 1 : -1];

static uartlink_link_endpoint_impl_t *endpoint_impl(uartlink_link_endpoint_t *endpoint)
{
    return endpoint == NULL ? NULL : (uartlink_link_endpoint_impl_t *)endpoint->storage;
}

static const uartlink_link_endpoint_impl_t *const_endpoint_impl(
    const uartlink_link_endpoint_t *endpoint)
{
    return endpoint == NULL ? NULL :
           (const uartlink_link_endpoint_impl_t *)endpoint->storage;
}

static bool endpoint_is_initialized(const uartlink_link_endpoint_impl_t *impl)
{
    return impl != NULL && impl->init_magic == UARTLINK_TARGET_INIT_MAGIC;
}

static void write_le16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & 0xffu);
    out[1] = (uint8_t)(value >> 8);
}

static uint16_t read_le16(const uint8_t *in)
{
    return (uint16_t)((uint16_t)in[0] | ((uint16_t)in[1] << 8));
}

static int32_t begin_encode(uint8_t *out, size_t *out_len)
{
    if (out_len == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    *out_len = 0u;
    return out == NULL ? UARTLINK_ERR_BAD_ARGUMENT : UARTLINK_OK;
}

static int32_t require_capacity(size_t required, size_t capacity)
{
    return capacity < required ? UARTLINK_ERR_BUFFER_TOO_SMALL : UARTLINK_OK;
}

static bool contract_id_is_valid(const uartlink_service_descriptor_t *descriptor)
{
    bool segment_start = true;

    if (descriptor->contract_id_len == 0u ||
        descriptor->contract_id_len > UARTLINK_SERVICE_CONTRACT_ID_MAX_LEN) {
        return false;
    }

    for (uint8_t i = 0u; i < descriptor->contract_id_len; i++) {
        const uint8_t ch = descriptor->contract_id[i];
        const bool lower = ch >= (uint8_t)'a' && ch <= (uint8_t)'z';
        const bool digit = ch >= (uint8_t)'0' && ch <= (uint8_t)'9';
        const bool underscore = ch == (uint8_t)'_';

        if (segment_start) {
            if (!lower && !digit) {
                return false;
            }
            segment_start = false;
        } else if (ch == (uint8_t)'.') {
            segment_start = true;
        } else if (!lower && !digit && !underscore) {
            return false;
        }
    }

    return !segment_start;
}

static bool config_is_valid(const uartlink_target_config_t *config)
{
    if (config == NULL ||
        config->min_link_version != UARTLINK_LINK_VERSION_1 ||
        config->max_link_version != UARTLINK_LINK_VERSION_1 ||
        config->link_mtu < UARTLINK_LINK_V1_MIN_MTU ||
        config->link_mtu > UARTLINK_NORMAL_MAX_PAYLOAD ||
        (config->service_count > 0u &&
         (config->catalog == NULL || config->service_states == NULL))) {
        return false;
    }

    for (uint8_t i = 0u; i < config->service_count; i++) {
        const uartlink_service_descriptor_t *descriptor = &config->catalog[i];
        if (descriptor->handle == UARTLINK_SERVICE_LINK_MANAGEMENT ||
            !contract_id_is_valid(descriptor) ||
            (descriptor->major == 0u && descriptor->minor != 0u)) {
            return false;
        }
        for (uint8_t j = (uint8_t)(i + 1u); j < config->service_count; j++) {
            if (descriptor->handle == config->catalog[j].handle) {
                return false;
            }
        }
    }

    return true;
}

static void sync_parser_counters(uartlink_link_endpoint_impl_t *impl)
{
    impl->counters.rx_crc_errors = impl->parser.rx_crc_errors;
    impl->counters.rx_length_errors = impl->parser.rx_length_errors;
    impl->counters.rx_version_errors = impl->parser.rx_version_errors;
    impl->counters.rx_resyncs = impl->parser.rx_resyncs;
}

static void reset_service_states(uartlink_link_endpoint_impl_t *impl)
{
    for (uint8_t i = 0u; i < impl->service_count; i++) {
        uartlink_service_state_t *state = &impl->service_states[i];
        const uartlink_rx_callback_t callback = state->rx_callback;
        void *const context = state->rx_context;
        memset(state, 0, sizeof(*state));
        state->rx_callback = callback;
        state->rx_context = context;
    }
}

static void clear_pending_tx(uartlink_link_endpoint_impl_t *impl)
{
    impl->tx_pending = false;
    impl->tx_len = 0u;
    impl->tx_service = UARTLINK_SERVICE_LINK_MANAGEMENT;
    memset(impl->management_tx, 0, sizeof(impl->management_tx));
    impl->management_tx_head = 0u;
    impl->management_tx_count = 0u;
    impl->acknowledged_reply_pending = false;
    impl->tx_take_pending = false;
    impl->tx_take_is_management = false;
}

static void enter_fault(uartlink_link_endpoint_impl_t *impl)
{
    if (impl->state == UARTLINK_LINK_ACTIVE) {
        impl->state = UARTLINK_LINK_FAULT;
        impl->counters.link_faults++;
        reset_service_states(impl);
        clear_pending_tx(impl);
    }
}

static void clear_session(uartlink_link_endpoint_impl_t *impl)
{
    const uint16_t crc_errors = impl->parser.rx_crc_errors;
    const uint16_t length_errors = impl->parser.rx_length_errors;
    const uint16_t version_errors = impl->parser.rx_version_errors;
    const uint16_t resyncs = impl->parser.rx_resyncs;

    impl->session_generation++;
    impl->state = UARTLINK_LINK_INACTIVE;
    impl->active_link_version = 0u;
    impl->negotiated_payload = 0u;
    reset_service_states(impl);
    clear_pending_tx(impl);

    uartlink_init_frame_parser(&impl->parser, UARTLINK_BOOTSTRAP_PAYLOAD_MTU);
    impl->parser.rx_crc_errors = crc_errors;
    impl->parser.rx_length_errors = length_errors;
    impl->parser.rx_version_errors = version_errors;
    impl->parser.rx_resyncs = resyncs;
}

static int32_t find_service_index(const uartlink_link_endpoint_impl_t *impl,
                                  uint8_t handle)
{
    if (impl == NULL) {
        return -1;
    }
    for (uint8_t i = 0u; i < impl->service_count; i++) {
        if (impl->catalog[i].handle == handle) {
            return (int32_t)i;
        }
    }
    return -1;
}

static uint8_t rx_queue_free_slots(const uartlink_service_state_t *state)
{
    return state->rx_pending ? 0u : 1u;
}

static int32_t management_fault(uartlink_link_endpoint_impl_t *impl)
{
    impl->counters.rx_malformed_management_errors++;
    enter_fault(impl);
    return UARTLINK_ERR_MALFORMED_MANAGEMENT;
}

static int32_t queue_management_payload(uartlink_link_endpoint_impl_t *impl,
                                        const uint8_t *payload,
                                        uint16_t payload_len,
                                        bool acknowledged_reply)
{
    if (impl == NULL || (payload_len > 0u && payload == NULL)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (impl->management_tx_count >= UARTLINK_LINK_MANAGEMENT_RESERVE) {
        return UARTLINK_ERR_TRANSACTION_BUSY;
    }
    if (acknowledged_reply && impl->acknowledged_reply_pending) {
        return UARTLINK_ERR_TRANSACTION_BUSY;
    }

    const uint8_t slot_index = (uint8_t)((impl->management_tx_head +
                                          impl->management_tx_count) %
                                         UARTLINK_LINK_MANAGEMENT_RESERVE);
    uartlink_management_tx_slot_t *slot = &impl->management_tx[slot_index];
    size_t encoded_len = 0u;
    const int32_t result = uartlink_encode_frame(
        UARTLINK_SERVICE_LINK_MANAGEMENT, payload, payload_len,
        slot->buffer, sizeof(slot->buffer), &encoded_len);
    if (result != UARTLINK_OK) {
        return result;
    }
    slot->len = encoded_len;
    slot->acknowledged_reply = acknowledged_reply;
    impl->management_tx_count++;
    if (acknowledged_reply) {
        impl->acknowledged_reply_pending = true;
    }
    impl->counters.tx_frames++;
    return UARTLINK_OK;
}

static int32_t queue_acknowledged_management_reply(
    uartlink_link_endpoint_impl_t *impl,
    const uint8_t *payload,
    uint16_t payload_len)
{
    const int32_t result = queue_management_payload(
        impl, payload, payload_len, true);
    if (result != UARTLINK_OK) {
        enter_fault(impl);
    }
    return result;
}

static int32_t try_queue_pending_credit_update(
    uartlink_link_endpoint_impl_t *impl,
    uint8_t service_index)
{
    uartlink_service_state_t *state = &impl->service_states[service_index];
    if (!state->rx_credit_update_pending) {
        return UARTLINK_OK;
    }

    const uint8_t available_credit = rx_queue_free_slots(state);
    if (state->rx_advertised_credit >= available_credit) {
        state->rx_credit_update_pending = false;
        return UARTLINK_OK;
    }

    uint8_t payload[4];
    size_t payload_len = 0u;
    int32_t result = uartlink_encode_credit_update(
        impl->catalog[service_index].handle,
        available_credit,
        payload,
        sizeof(payload),
        &payload_len);
    if (result == UARTLINK_OK) {
        result = queue_management_payload(
            impl, payload, (uint16_t)payload_len, false);
    }
    if (result == UARTLINK_OK) {
        state->rx_advertised_credit = available_credit;
        state->rx_credit_update_pending = false;
        impl->counters.credit_updates_tx++;
    }
    return result;
}

static int32_t try_queue_pending_credit_updates(
    uartlink_link_endpoint_impl_t *impl)
{
    for (uint8_t index = 0u; index < impl->service_count; index++) {
        const int32_t result = try_queue_pending_credit_update(impl, index);
        if (result == UARTLINK_ERR_TRANSACTION_BUSY) {
            return UARTLINK_OK;
        }
        if (result != UARTLINK_OK) {
            enter_fault(impl);
            return result;
        }
    }
    return UARTLINK_OK;
}

int32_t uartlink_target_init(uartlink_link_endpoint_t *endpoint,
                             const uartlink_target_config_t *config)
{
    if (endpoint == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    memset(endpoint, 0, sizeof(*endpoint));
    if (!config_is_valid(config)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    impl->init_magic = UARTLINK_TARGET_INIT_MAGIC;
    impl->state = UARTLINK_LINK_INACTIVE;
    impl->session_generation = 1u;
    impl->min_link_version = config->min_link_version;
    impl->max_link_version = config->max_link_version;
    impl->target_link_mtu = config->link_mtu;
    impl->catalog = config->catalog;
    impl->service_states = config->service_states;
    impl->service_count = config->service_count;
    memset(impl->service_states, 0,
           (size_t)impl->service_count * sizeof(impl->service_states[0]));
    uartlink_init_frame_parser(&impl->parser, UARTLINK_BOOTSTRAP_PAYLOAD_MTU);
    return UARTLINK_OK;
}

int32_t uartlink_set_rx_callback(uartlink_link_endpoint_t *endpoint,
                                 uint8_t service,
                                 uartlink_rx_callback_t callback,
                                 void *context)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (!endpoint_is_initialized(impl) || callback == NULL ||
        impl->state != UARTLINK_LINK_INACTIVE) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    const int32_t index = find_service_index(impl, service);
    if (index < 0 || service == UARTLINK_SERVICE_LINK_MANAGEMENT) {
        return UARTLINK_ERR_UNKNOWN_SERVICE;
    }

    impl->service_states[index].rx_callback = callback;
    impl->service_states[index].rx_context = context;
    return UARTLINK_OK;
}

uartlink_link_state_t uartlink_get_state(const uartlink_link_endpoint_t *endpoint)
{
    const uartlink_link_endpoint_impl_t *impl = const_endpoint_impl(endpoint);
    return endpoint_is_initialized(impl) ? impl->state : UARTLINK_LINK_FAULT;
}

uint8_t uartlink_get_active_link_version(const uartlink_link_endpoint_t *endpoint)
{
    const uartlink_link_endpoint_impl_t *impl = const_endpoint_impl(endpoint);
    return endpoint_is_initialized(impl) ? impl->active_link_version : 0u;
}

uint16_t uartlink_get_negotiated_payload(const uartlink_link_endpoint_t *endpoint)
{
    const uartlink_link_endpoint_impl_t *impl = const_endpoint_impl(endpoint);
    return endpoint_is_initialized(impl) ? impl->negotiated_payload : 0u;
}

uint16_t uartlink_get_session_generation(const uartlink_link_endpoint_t *endpoint)
{
    const uartlink_link_endpoint_impl_t *impl = const_endpoint_impl(endpoint);
    return endpoint_is_initialized(impl) ? impl->session_generation : 0u;
}

const uartlink_link_counters_t *uartlink_get_counters(const uartlink_link_endpoint_t *endpoint)
{
    const uartlink_link_endpoint_impl_t *impl = const_endpoint_impl(endpoint);
    return endpoint_is_initialized(impl) ? &impl->counters : NULL;
}

uint8_t uartlink_get_tx_credit(const uartlink_link_endpoint_t *endpoint, uint8_t service)
{
    const uartlink_link_endpoint_impl_t *impl = const_endpoint_impl(endpoint);
    const int32_t index = endpoint_is_initialized(impl) ?
                          find_service_index(impl, service) : -1;
    return index < 0 ? 0u : impl->service_states[index].tx_credit;
}

uint8_t uartlink_get_rx_advertised_credit(const uartlink_link_endpoint_t *endpoint,
                                          uint8_t service)
{
    const uartlink_link_endpoint_impl_t *impl = const_endpoint_impl(endpoint);
    const int32_t index = endpoint_is_initialized(impl) ?
                          find_service_index(impl, service) : -1;
    return index < 0 ? 0u : impl->service_states[index].rx_advertised_credit;
}

int32_t uartlink_send_normal_frame(uartlink_link_endpoint_t *endpoint,
                                   uint8_t service,
                                   const uint8_t *payload,
                                   uint16_t payload_len)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (!endpoint_is_initialized(impl) || (payload_len > 0u && payload == NULL)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (impl->state == UARTLINK_LINK_FAULT) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    if (impl->state != UARTLINK_LINK_ACTIVE) {
        return UARTLINK_ERR_NOT_ACTIVE;
    }
    const int32_t index = find_service_index(impl, service);
    if (index < 0 || service == UARTLINK_SERVICE_LINK_MANAGEMENT) {
        return UARTLINK_ERR_UNKNOWN_SERVICE;
    }
    if (payload_len > impl->negotiated_payload) {
        return UARTLINK_ERR_PAYLOAD_TOO_LONG;
    }
    if (impl->service_states[index].tx_credit == 0u) {
        return UARTLINK_ERR_NO_CREDIT;
    }
    if (impl->tx_pending) {
        return UARTLINK_ERR_TRANSACTION_BUSY;
    }

    size_t encoded_len = 0u;
    const int32_t result = uartlink_encode_frame(service, payload, payload_len,
                                                  impl->tx_buffer,
                                                  sizeof(impl->tx_buffer),
                                                  &encoded_len);
    if (result != UARTLINK_OK) {
        return result;
    }
    impl->tx_len = encoded_len;
    impl->tx_service = service;
    impl->tx_pending = true;
    impl->service_states[index].tx_credit--;
    impl->counters.tx_frames++;
    return UARTLINK_OK;
}

int32_t uartlink_send_credit_update(uartlink_link_endpoint_t *endpoint,
                                    uint8_t service,
                                    uint8_t available_credit)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (!endpoint_is_initialized(impl)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (impl->state == UARTLINK_LINK_FAULT) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    if (impl->state != UARTLINK_LINK_ACTIVE) {
        return UARTLINK_ERR_NOT_ACTIVE;
    }
    const int32_t index = find_service_index(impl, service);
    if (index < 0 || available_credit > 127u ||
        available_credit > rx_queue_free_slots(&impl->service_states[index]) ||
        available_credit < impl->service_states[index].rx_advertised_credit) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    uint8_t payload[4];
    size_t payload_len = 0u;
    int32_t result = uartlink_encode_credit_update(service, available_credit,
                                                    payload, sizeof(payload),
                                                    &payload_len);
    if (result == UARTLINK_OK) {
        result = queue_management_payload(impl, payload, (uint16_t)payload_len, false);
    }
    if (result == UARTLINK_OK) {
        impl->service_states[index].rx_advertised_credit = available_credit;
        if (available_credit >=
            rx_queue_free_slots(&impl->service_states[index])) {
            impl->service_states[index].rx_credit_update_pending = false;
        }
        impl->counters.credit_updates_tx++;
    }
    return result;
}

int32_t uartlink_release_rx_slot(uartlink_link_endpoint_t *endpoint, uint8_t service)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (!endpoint_is_initialized(impl)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (impl->state == UARTLINK_LINK_FAULT) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    if (impl->state != UARTLINK_LINK_ACTIVE) {
        return UARTLINK_ERR_NOT_ACTIVE;
    }
    const int32_t index = find_service_index(impl, service);
    if (index < 0) {
        return UARTLINK_ERR_UNKNOWN_SERVICE;
    }
    uartlink_service_state_t *state = &impl->service_states[index];
    state->rx_pending = false;
    state->rx_payload_len = 0u;
    const uint8_t free_slots = rx_queue_free_slots(state);
    if (state->rx_advertised_credit >= free_slots) {
        return UARTLINK_OK;
    }
    state->rx_credit_update_pending = true;
    const int32_t result = try_queue_pending_credit_update(
        impl, (uint8_t)index);
    return result == UARTLINK_ERR_TRANSACTION_BUSY ? UARTLINK_OK : result;
}

int32_t uartlink_send_boot_notice(uartlink_link_endpoint_t *endpoint)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (!endpoint_is_initialized(impl)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (impl->state == UARTLINK_LINK_FAULT) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    uint8_t payload[2];
    size_t payload_len = 0u;
    const int32_t result = uartlink_encode_empty_management(
        UARTLINK_LINK_OP_BOOT_NOTICE, 0u, payload, sizeof(payload), &payload_len);
    if (result != UARTLINK_OK) {
        return result;
    }
    clear_session(impl);
    return queue_management_payload(impl, payload, (uint16_t)payload_len, false);
}

int32_t uartlink_take_tx(uartlink_link_endpoint_t *endpoint,
                         uint8_t *out,
                         size_t out_capacity,
                         size_t *out_len,
                         uartlink_tx_info_t *out_info)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (out_len == NULL || out_info == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    *out_len = 0u;
    *out_info = (uartlink_tx_info_t){ UARTLINK_TX_KIND_NONE,
                                      UARTLINK_SERVICE_LINK_MANAGEMENT };
    if (!endpoint_is_initialized(impl) || out == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    const uint8_t *buffer;
    size_t length;
    bool management;
    if (impl->tx_take_pending && impl->tx_take_is_management) {
        buffer = impl->management_tx[impl->management_tx_head].buffer;
        length = impl->management_tx[impl->management_tx_head].len;
        management = true;
    } else if (impl->tx_take_pending) {
        buffer = impl->tx_buffer;
        length = impl->tx_len;
        management = false;
    } else if (impl->management_tx_count > 0u) {
        buffer = impl->management_tx[impl->management_tx_head].buffer;
        length = impl->management_tx[impl->management_tx_head].len;
        management = true;
    } else if (impl->tx_pending) {
        buffer = impl->tx_buffer;
        length = impl->tx_len;
        management = false;
    } else {
        return UARTLINK_OK;
    }
    if (out_capacity < length) {
        return UARTLINK_ERR_BUFFER_TOO_SMALL;
    }
    if (!impl->tx_take_pending) {
        impl->tx_take_pending = true;
        impl->tx_take_is_management = management;
    }
    memcpy(out, buffer, length);
    *out_len = length;
    out_info->kind = management ? UARTLINK_TX_KIND_LINK_MANAGEMENT :
                                  UARTLINK_TX_KIND_NORMAL_SERVICE;
    out_info->service = management ? UARTLINK_SERVICE_LINK_MANAGEMENT :
                                     impl->tx_service;
    return UARTLINK_OK;
}

int32_t uartlink_ack_tx(uartlink_link_endpoint_t *endpoint)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (!endpoint_is_initialized(impl)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (impl->tx_take_pending && impl->tx_take_is_management) {
        if (impl->management_tx[impl->management_tx_head].acknowledged_reply) {
            impl->acknowledged_reply_pending = false;
        }
        memset(&impl->management_tx[impl->management_tx_head], 0,
               sizeof(impl->management_tx[impl->management_tx_head]));
        impl->management_tx_head = (uint8_t)((impl->management_tx_head + 1u) %
                                             UARTLINK_LINK_MANAGEMENT_RESERVE);
        impl->management_tx_count--;
    } else if (impl->tx_take_pending) {
        impl->tx_pending = false;
        impl->tx_len = 0u;
        impl->tx_service = UARTLINK_SERVICE_LINK_MANAGEMENT;
    }
    impl->tx_take_pending = false;
    impl->tx_take_is_management = false;
    return try_queue_pending_credit_updates(impl);
}

int32_t uartlink_cancel_normal_tx(uartlink_link_endpoint_t *endpoint)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (!endpoint_is_initialized(impl) || !impl->tx_take_pending ||
        impl->tx_take_is_management || !impl->tx_pending) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    const int32_t index = find_service_index(impl, impl->tx_service);
    if (index < 0 || impl->service_states[index].tx_credit >= 127u) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }

    impl->service_states[index].tx_credit++;
    impl->tx_pending = false;
    impl->tx_len = 0u;
    impl->tx_service = UARTLINK_SERVICE_LINK_MANAGEMENT;
    impl->tx_take_pending = false;
    impl->tx_take_is_management = false;
    if (impl->counters.tx_frames > 0u) {
        impl->counters.tx_frames--;
    }
    return UARTLINK_OK;
}

void uartlink_force_fault(uartlink_link_endpoint_t *endpoint)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (!endpoint_is_initialized(impl)) {
        return;
    }
    if (impl->state != UARTLINK_LINK_FAULT) {
        impl->counters.link_faults++;
    }
    impl->state = UARTLINK_LINK_FAULT;
    reset_service_states(impl);
    clear_pending_tx(impl);
}

int32_t uartlink_take_rx(uartlink_link_endpoint_t *endpoint,
                         uint8_t *service,
                         uint8_t *out,
                         size_t out_capacity,
                         uint16_t *out_len)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (out_len == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    *out_len = 0u;
    if (!endpoint_is_initialized(impl) || service == NULL || out == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (impl->state == UARTLINK_LINK_FAULT) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    for (uint8_t i = 0u; i < impl->service_count; i++) {
        uartlink_service_state_t *state = &impl->service_states[i];
        if (!state->rx_pending) {
            continue;
        }
        if (out_capacity < state->rx_payload_len) {
            return UARTLINK_ERR_BUFFER_TOO_SMALL;
        }
        *service = impl->catalog[i].handle;
        memcpy(out, state->rx_payload, state->rx_payload_len);
        *out_len = state->rx_payload_len;
        state->rx_pending = false;
        state->rx_payload_len = 0u;
        return UARTLINK_OK;
    }
    return UARTLINK_OK;
}

static uint8_t nearest_supported_version(const uartlink_link_endpoint_impl_t *impl,
                                         const uartlink_establish_t *request)
{
    if (request->max_link_version < impl->min_link_version) {
        return impl->min_link_version;
    }
    return impl->max_link_version;
}

static int32_t handle_establish(uartlink_link_endpoint_impl_t *impl,
                                const uartlink_link_management_message_t *message)
{
    const uartlink_establish_t *request = &message->body.establish;
    if (request->min_link_version > request->max_link_version) {
        return management_fault(impl);
    }

    uint8_t status = UARTLINK_ESTABLISH_ACCEPTED;
    uint8_t version;
    if (request->max_link_version < impl->min_link_version ||
        request->min_link_version > impl->max_link_version) {
        status = UARTLINK_ESTABLISH_NO_COMMON_LINK_VERSION;
        version = nearest_supported_version(impl, request);
    } else {
        version = request->max_link_version < impl->max_link_version ?
                  request->max_link_version : impl->max_link_version;
        if (request->max_link_mtu < impl->target_link_mtu) {
            status = UARTLINK_ESTABLISH_MTU_TOO_SMALL;
        }
    }

    uint8_t reply[UARTLINK_BOOTSTRAP_PAYLOAD_MTU];
    size_t reply_len = 0u;
    int32_t result = uartlink_encode_establish_reply(
        message->transaction_id, status, version, impl->target_link_mtu,
        reply, sizeof(reply), &reply_len);
    if (result != UARTLINK_OK) {
        return result;
    }

    clear_session(impl);
    result = queue_acknowledged_management_reply(
        impl, reply, (uint16_t)reply_len);
    if (result != UARTLINK_OK) {
        return result;
    }
    if (status == UARTLINK_ESTABLISH_ACCEPTED) {
        impl->state = UARTLINK_LINK_ACTIVE;
        impl->active_link_version = version;
        impl->negotiated_payload = impl->target_link_mtu;
        impl->parser.max_payload_len = impl->target_link_mtu;
    }
    return UARTLINK_OK;
}

static int32_t handle_management(uartlink_link_endpoint_impl_t *impl,
                                 const uartlink_frame_t *frame)
{
    if (impl->state == UARTLINK_LINK_FAULT) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    uartlink_link_management_message_t message;
    const int32_t decoded = uartlink_decode_management(
        frame->payload, frame->payload_len, &message);
    if (decoded != UARTLINK_OK) {
        (void)management_fault(impl);
        return decoded;
    }

    uint8_t payload[UARTLINK_NORMAL_MAX_PAYLOAD];
    size_t payload_len = 0u;
    int32_t result;
    switch (message.op) {
    case UARTLINK_LINK_OP_ESTABLISH:
        return handle_establish(impl, &message);

    case UARTLINK_LINK_OP_GET_SERVICE_COUNT:
        if (impl->state != UARTLINK_LINK_ACTIVE) {
            return management_fault(impl);
        }
        if (impl->acknowledged_reply_pending) {
            return management_fault(impl);
        }
        result = uartlink_encode_service_count(
            message.transaction_id, impl->service_count, NULL, 0u,
            impl->negotiated_payload, payload, sizeof(payload), &payload_len);
        return result == UARTLINK_OK ?
               queue_acknowledged_management_reply(
                   impl, payload, (uint16_t)payload_len) : result;

    case UARTLINK_LINK_OP_GET_SERVICE_DESCRIPTOR:
        if (impl->state != UARTLINK_LINK_ACTIVE ||
            message.body.descriptor_ordinal >= impl->service_count) {
            return management_fault(impl);
        }
        if (impl->acknowledged_reply_pending) {
            return management_fault(impl);
        }
        result = uartlink_encode_service_descriptor(
            message.transaction_id, message.body.descriptor_ordinal,
            &impl->catalog[message.body.descriptor_ordinal],
            payload, sizeof(payload), &payload_len);
        return result == UARTLINK_OK ?
               queue_acknowledged_management_reply(
                   impl, payload, (uint16_t)payload_len) : result;

    case UARTLINK_LINK_OP_CREDIT_UPDATE: {
        if (impl->state != UARTLINK_LINK_ACTIVE) {
            return management_fault(impl);
        }
        const int32_t index = find_service_index(
            impl, message.body.credit_update.service_id);
        if (index < 0 || message.body.credit_update.available_credit > 127u ||
            message.body.credit_update.available_credit <
                impl->service_states[index].tx_credit) {
            return management_fault(impl);
        }
        impl->service_states[index].tx_credit =
            message.body.credit_update.available_credit;
        impl->counters.credit_updates_rx++;
        return UARTLINK_OK;
    }

    default:
        return management_fault(impl);
    }
}

int32_t uartlink_receive_byte(uartlink_link_endpoint_t *endpoint, uint8_t byte)
{
    uartlink_link_endpoint_impl_t *impl = endpoint_impl(endpoint);
    if (!endpoint_is_initialized(impl)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    uartlink_frame_t frame;
    bool ready = false;
    const int32_t result = uartlink_feed_frame_parser(&impl->parser, byte,
                                                       &frame, &ready);
    sync_parser_counters(impl);
    if (result == UARTLINK_ERR_BAD_CRC || result == UARTLINK_ERR_BAD_VERSION ||
        result == UARTLINK_ERR_BAD_LENGTH) {
        enter_fault(impl);
        return result;
    }
    if (result != UARTLINK_OK || !ready) {
        return result;
    }
    if (impl->state == UARTLINK_LINK_FAULT) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    impl->counters.rx_frames++;
    if (frame.service == UARTLINK_SERVICE_LINK_MANAGEMENT) {
        return handle_management(impl, &frame);
    }
    if (impl->state != UARTLINK_LINK_ACTIVE) {
        return UARTLINK_ERR_NOT_ACTIVE;
    }
    const int32_t index = find_service_index(impl, frame.service);
    if (index < 0) {
        impl->counters.rx_unknown_service_errors++;
        enter_fault(impl);
        return UARTLINK_ERR_UNKNOWN_SERVICE;
    }
    uartlink_service_state_t *state = &impl->service_states[index];
    if (state->rx_advertised_credit == 0u || state->rx_pending) {
        enter_fault(impl);
        return UARTLINK_ERR_NO_CREDIT;
    }
    state->rx_advertised_credit--;
    if (state->rx_callback != NULL) {
        state->rx_pending = true;
        const uartlink_rx_action_t action = state->rx_callback(
            state->rx_context, frame.payload, frame.payload_len);
        if (action == UARTLINK_RX_RETAIN) {
            return UARTLINK_OK;
        }
        if (action != UARTLINK_RX_RELEASE) {
            enter_fault(impl);
            return UARTLINK_ERR_BAD_ARGUMENT;
        }
        return uartlink_release_rx_slot(endpoint, frame.service);
    }
    state->rx_payload_len = frame.payload_len;
    memcpy(state->rx_payload, frame.payload, frame.payload_len);
    state->rx_pending = true;
    return UARTLINK_OK;
}

int32_t uartlink_encode_establish_reply(uint8_t transaction_id,
                                        uint8_t status,
                                        uint8_t link_version,
                                        uint16_t link_mtu,
                                        uint8_t *out,
                                        size_t out_capacity,
                                        size_t *out_len)
{
    const int32_t args = begin_encode(out, out_len);
    if (args != UARTLINK_OK) {
        return args;
    }
    if (require_capacity(6u, out_capacity) != UARTLINK_OK) {
        return UARTLINK_ERR_BUFFER_TOO_SMALL;
    }
    out[0] = UARTLINK_LINK_OP_ESTABLISH_REPLY;
    out[1] = transaction_id;
    out[2] = status;
    out[3] = link_version;
    write_le16(&out[4], link_mtu);
    *out_len = 6u;
    return UARTLINK_OK;
}

static bool tlvs_are_well_formed(const uint8_t *tlvs, size_t tlvs_len)
{
    size_t offset = 0u;
    if (tlvs_len > 0u && tlvs == NULL) {
        return false;
    }
    while (offset < tlvs_len) {
        if (tlvs_len - offset < 2u) {
            return false;
        }
        const size_t value_len = tlvs[offset + 1u];
        offset += 2u;
        if (value_len > tlvs_len - offset) {
            return false;
        }
        offset += value_len;
    }
    return true;
}

int32_t uartlink_encode_service_count(uint8_t transaction_id,
                                      uint8_t service_count,
                                      const uint8_t *tlvs,
                                      size_t tlvs_len,
                                      uint16_t selected_mtu,
                                      uint8_t *out,
                                      size_t out_capacity,
                                      size_t *out_len)
{
    const int32_t args = begin_encode(out, out_len);
    const size_t required = 3u + tlvs_len;
    if (args != UARTLINK_OK) {
        return args;
    }
    if (!tlvs_are_well_formed(tlvs, tlvs_len)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (required > selected_mtu || required > UARTLINK_NORMAL_MAX_PAYLOAD) {
        return UARTLINK_ERR_PAYLOAD_TOO_LONG;
    }
    if (require_capacity(required, out_capacity) != UARTLINK_OK) {
        return UARTLINK_ERR_BUFFER_TOO_SMALL;
    }
    out[0] = UARTLINK_LINK_OP_SERVICE_COUNT;
    out[1] = transaction_id;
    out[2] = service_count;
    if (tlvs_len > 0u) {
        memcpy(&out[3], tlvs, tlvs_len);
    }
    *out_len = required;
    return UARTLINK_OK;
}

int32_t uartlink_encode_service_descriptor(uint8_t transaction_id,
                                           uint8_t ordinal,
                                           const uartlink_service_descriptor_t *descriptor,
                                           uint8_t *out,
                                           size_t out_capacity,
                                           size_t *out_len)
{
    const int32_t args = begin_encode(out, out_len);
    if (args != UARTLINK_OK) {
        return args;
    }
    if (descriptor == NULL || descriptor->handle == 0u ||
        !contract_id_is_valid(descriptor) ||
        (descriptor->major == 0u && descriptor->minor != 0u)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    const size_t required = 7u + descriptor->contract_id_len;
    if (require_capacity(required, out_capacity) != UARTLINK_OK) {
        return UARTLINK_ERR_BUFFER_TOO_SMALL;
    }
    out[0] = UARTLINK_LINK_OP_SERVICE_DESCRIPTOR;
    out[1] = transaction_id;
    out[2] = ordinal;
    out[3] = descriptor->handle;
    out[4] = descriptor->major;
    out[5] = descriptor->minor;
    out[6] = descriptor->contract_id_len;
    memcpy(&out[7], descriptor->contract_id, descriptor->contract_id_len);
    *out_len = required;
    return UARTLINK_OK;
}

int32_t uartlink_encode_credit_update(uint8_t service_id,
                                      uint8_t available_credit,
                                      uint8_t *out,
                                      size_t out_capacity,
                                      size_t *out_len)
{
    const int32_t args = begin_encode(out, out_len);
    if (args != UARTLINK_OK) {
        return args;
    }
    if (service_id == 0u || available_credit > 127u) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (require_capacity(4u, out_capacity) != UARTLINK_OK) {
        return UARTLINK_ERR_BUFFER_TOO_SMALL;
    }
    out[0] = UARTLINK_LINK_OP_CREDIT_UPDATE;
    out[1] = 0u;
    out[2] = service_id;
    out[3] = available_credit;
    *out_len = 4u;
    return UARTLINK_OK;
}

int32_t uartlink_encode_empty_management(uartlink_link_op_t op,
                                         uint8_t transaction_id,
                                         uint8_t *out,
                                         size_t out_capacity,
                                         size_t *out_len)
{
    const int32_t args = begin_encode(out, out_len);
    if (args != UARTLINK_OK) {
        return args;
    }
    if (op != UARTLINK_LINK_OP_GET_SERVICE_COUNT &&
        op != UARTLINK_LINK_OP_BOOT_NOTICE) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (require_capacity(2u, out_capacity) != UARTLINK_OK) {
        return UARTLINK_ERR_BUFFER_TOO_SMALL;
    }
    out[0] = (uint8_t)op;
    out[1] = transaction_id;
    *out_len = 2u;
    return UARTLINK_OK;
}

int32_t uartlink_decode_management(const uint8_t *payload,
                                   uint16_t payload_len,
                                   uartlink_link_management_message_t *out)
{
    if (payload == NULL || out == NULL || payload_len < 2u) {
        return UARTLINK_ERR_MALFORMED_MANAGEMENT;
    }
    uartlink_link_management_message_t message;
    memset(&message, 0, sizeof(message));
    message.op = (uartlink_link_op_t)payload[0];
    message.transaction_id = payload[1];
    switch (message.op) {
    case UARTLINK_LINK_OP_ESTABLISH:
        if (payload_len != 6u) {
            return UARTLINK_ERR_MALFORMED_MANAGEMENT;
        }
        message.body.establish.min_link_version = payload[2];
        message.body.establish.max_link_version = payload[3];
        message.body.establish.max_link_mtu = read_le16(&payload[4]);
        break;
    case UARTLINK_LINK_OP_GET_SERVICE_COUNT:
        if (payload_len != 2u) {
            return UARTLINK_ERR_MALFORMED_MANAGEMENT;
        }
        break;
    case UARTLINK_LINK_OP_GET_SERVICE_DESCRIPTOR:
        if (payload_len != 3u) {
            return UARTLINK_ERR_MALFORMED_MANAGEMENT;
        }
        message.body.descriptor_ordinal = payload[2];
        break;
    case UARTLINK_LINK_OP_CREDIT_UPDATE:
        if (payload_len != 4u || payload[1] != 0u ||
            payload[2] == 0u || payload[3] > 127u) {
            return UARTLINK_ERR_MALFORMED_MANAGEMENT;
        }
        message.body.credit_update.service_id = payload[2];
        message.body.credit_update.available_credit = payload[3];
        break;
    default:
        return UARTLINK_ERR_MALFORMED_MANAGEMENT;
    }
    *out = message;
    return UARTLINK_OK;
}

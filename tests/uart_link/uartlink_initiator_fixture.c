#include "uartlink_initiator_fixture.h"

#include <string.h>

#include "uartlink_management.h"
#include "uartlink_result.h"

static void write_le16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & 0xffu);
    out[1] = (uint8_t)(value >> 8);
}

static uint16_t read_le16(const uint8_t *in)
{
    return (uint16_t)((uint16_t)in[0] | ((uint16_t)in[1] << 8));
}

static void clear_discovery(uartlink_initiator_fixture_t *fixture)
{
    fixture->service_count_known = false;
    fixture->service_count = 0u;
    memset(fixture->descriptor_present, 0, sizeof(fixture->descriptor_present));
    memset(fixture->descriptors, 0, sizeof(fixture->descriptors));
}

static void clear_session(uartlink_initiator_fixture_t *fixture)
{
    fixture->active = false;
    fixture->active_link_version = 0u;
    fixture->negotiated_payload = 0u;
    clear_discovery(fixture);
    memset(fixture->bindings, 0, sizeof(fixture->bindings));
    memset(fixture->pending_tx_credit, 0, sizeof(fixture->pending_tx_credit));
    fixture->pending = UARTLINK_FIXTURE_PENDING_NONE;
    fixture->pending_transaction_id = 0u;
    fixture->pending_descriptor_ordinal = 0u;
    fixture->rx_pending = false;
    fixture->rx_payload_len = 0u;
    uartlink_init_frame_parser(&fixture->parser, UARTLINK_BOOTSTRAP_PAYLOAD_MTU);
}

static void clear_pending(uartlink_initiator_fixture_t *fixture)
{
    fixture->pending = UARTLINK_FIXTURE_PENDING_NONE;
    fixture->pending_transaction_id = 0u;
    fixture->pending_descriptor_ordinal = 0u;
}

static uint8_t take_transaction_id(uartlink_initiator_fixture_t *fixture)
{
    const uint8_t result = fixture->next_transaction_id;
    fixture->next_transaction_id++;
    if (fixture->next_transaction_id == 0u) {
        fixture->next_transaction_id = 1u;
    }
    return result;
}

static int find_binding(const uartlink_initiator_fixture_t *fixture, uint8_t handle)
{
    for (size_t i = 0u; i < UARTLINK_FIXTURE_MAX_SERVICES; i++) {
        if (fixture->bindings[i].used && fixture->bindings[i].handle == handle) {
            return (int)i;
        }
    }
    return -1;
}

static int begin_acknowledged_request(uartlink_initiator_fixture_t *fixture)
{
    if (fixture == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (fixture->faulted) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    return fixture->pending == UARTLINK_FIXTURE_PENDING_NONE ?
           UARTLINK_OK : UARTLINK_ERR_TRANSACTION_BUSY;
}

static void fault_if_active(uartlink_initiator_fixture_t *fixture)
{
    if (fixture->active) {
        fixture->faulted = true;
    }
}

void uartlink_initiator_fixture_init(uartlink_initiator_fixture_t *fixture)
{
    if (fixture == NULL) {
        return;
    }
    memset(fixture, 0, sizeof(*fixture));
    fixture->next_transaction_id = 1u;
    uartlink_init_frame_parser(&fixture->parser, UARTLINK_BOOTSTRAP_PAYLOAD_MTU);
}

bool uartlink_initiator_fixture_bind_service(uartlink_initiator_fixture_t *fixture,
                                             uint8_t handle)
{
    if (fixture == NULL || handle == 0u) {
        return false;
    }
    if (find_binding(fixture, handle) >= 0) {
        return true;
    }
    for (size_t i = 0u; i < UARTLINK_FIXTURE_MAX_SERVICES; i++) {
        if (!fixture->bindings[i].used) {
            fixture->bindings[i].used = true;
            fixture->bindings[i].handle = handle;
            fixture->bindings[i].tx_credit = fixture->pending_tx_credit[handle];
            fixture->pending_tx_credit[handle] = 0u;
            return true;
        }
    }
    return false;
}

int uartlink_initiator_fixture_make_establish_with(
    uartlink_initiator_fixture_t *fixture,
    uint8_t min_link_version, uint8_t max_link_version, uint16_t max_link_mtu,
    uint8_t *out, size_t out_capacity, size_t *out_len)
{
    if (fixture == NULL || out_len == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (fixture->faulted) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    uint8_t payload[6];
    const uint8_t transaction_id = fixture->next_transaction_id;
    payload[0] = UARTLINK_LINK_OP_ESTABLISH;
    payload[1] = transaction_id;
    payload[2] = min_link_version;
    payload[3] = max_link_version;
    write_le16(&payload[4], max_link_mtu);
    const int result = uartlink_encode_frame(
        UARTLINK_SERVICE_LINK_MANAGEMENT, payload, sizeof(payload),
        out, out_capacity, out_len);
    if (result != UARTLINK_OK) {
        return result;
    }
    clear_session(fixture);
    fixture->offered_min_version = min_link_version;
    fixture->offered_max_version = max_link_version;
    fixture->offered_max_mtu = max_link_mtu;
    fixture->pending_transaction_id = take_transaction_id(fixture);
    fixture->pending = UARTLINK_FIXTURE_PENDING_ESTABLISH;
    return UARTLINK_OK;
}

int uartlink_initiator_fixture_make_establish(
    uartlink_initiator_fixture_t *fixture,
    uint8_t *out, size_t out_capacity, size_t *out_len)
{
    return uartlink_initiator_fixture_make_establish_with(
        fixture, UARTLINK_LINK_VERSION_1, UARTLINK_LINK_VERSION_1, 85u,
        out, out_capacity, out_len);
}

static int make_active_request(uartlink_initiator_fixture_t *fixture,
                               uartlink_fixture_pending_t pending,
                               uint8_t ordinal,
                               const uint8_t *payload,
                               uint16_t payload_len,
                               uint8_t *out, size_t out_capacity, size_t *out_len)
{
    const int ready = begin_acknowledged_request(fixture);
    if (ready != UARTLINK_OK || out_len == NULL) {
        return ready == UARTLINK_OK ? UARTLINK_ERR_BAD_ARGUMENT : ready;
    }
    if (!fixture->active) {
        return UARTLINK_ERR_NOT_ACTIVE;
    }
    const int result = uartlink_encode_frame(
        UARTLINK_SERVICE_LINK_MANAGEMENT, payload, payload_len,
        out, out_capacity, out_len);
    if (result == UARTLINK_OK) {
        fixture->pending_transaction_id = payload[1];
        fixture->pending = pending;
        fixture->pending_descriptor_ordinal = ordinal;
        (void)take_transaction_id(fixture);
    }
    return result;
}

int uartlink_initiator_fixture_make_get_service_count(
    uartlink_initiator_fixture_t *fixture,
    uint8_t *out, size_t out_capacity, size_t *out_len)
{
    if (fixture == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    const uint8_t payload[] = {
        UARTLINK_LINK_OP_GET_SERVICE_COUNT, fixture->next_transaction_id
    };
    return make_active_request(fixture, UARTLINK_FIXTURE_PENDING_SERVICE_COUNT,
                               0u, payload, sizeof(payload),
                               out, out_capacity, out_len);
}

int uartlink_initiator_fixture_make_get_service_descriptor(
    uartlink_initiator_fixture_t *fixture, uint8_t ordinal,
    uint8_t *out, size_t out_capacity, size_t *out_len)
{
    if (fixture == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    const uint8_t payload[] = {
        UARTLINK_LINK_OP_GET_SERVICE_DESCRIPTOR,
        fixture->next_transaction_id,
        ordinal,
    };
    return make_active_request(fixture,
                               UARTLINK_FIXTURE_PENDING_SERVICE_DESCRIPTOR,
                               ordinal, payload, sizeof(payload),
                               out, out_capacity, out_len);
}

int uartlink_initiator_fixture_make_credit_update(
    uartlink_initiator_fixture_t *fixture, uint8_t service, uint8_t available_credit,
    uint8_t *out, size_t out_capacity, size_t *out_len)
{
    if (fixture == NULL || out_len == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (fixture->faulted) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    if (!fixture->active) {
        return UARTLINK_ERR_NOT_ACTIVE;
    }
    const int index = find_binding(fixture, service);
    if (index < 0) {
        return UARTLINK_ERR_UNKNOWN_SERVICE;
    }
    if (available_credit > 1u ||
        available_credit < fixture->bindings[index].rx_credit) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    const uint8_t payload[] = {
        UARTLINK_LINK_OP_CREDIT_UPDATE, 0u, service, available_credit
    };
    const int result = uartlink_encode_frame(
        UARTLINK_SERVICE_LINK_MANAGEMENT, payload, sizeof(payload),
        out, out_capacity, out_len);
    if (result == UARTLINK_OK) {
        fixture->bindings[index].rx_credit = available_credit;
    }
    return result;
}

int uartlink_initiator_fixture_make_normal_frame(
    uartlink_initiator_fixture_t *fixture, uint8_t service,
    const uint8_t *payload, uint16_t payload_len,
    uint8_t *out, size_t out_capacity, size_t *out_len)
{
    if (fixture == NULL || out_len == NULL ||
        (payload_len > 0u && payload == NULL)) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (fixture->faulted) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    if (!fixture->active) {
        return UARTLINK_ERR_NOT_ACTIVE;
    }
    const int index = find_binding(fixture, service);
    if (index < 0) {
        return UARTLINK_ERR_UNKNOWN_SERVICE;
    }
    if (payload_len > fixture->negotiated_payload) {
        return UARTLINK_ERR_PAYLOAD_TOO_LONG;
    }
    if (fixture->bindings[index].tx_credit == 0u) {
        return UARTLINK_ERR_NO_CREDIT;
    }
    const int result = uartlink_encode_frame(service, payload, payload_len,
                                              out, out_capacity, out_len);
    if (result == UARTLINK_OK) {
        fixture->bindings[index].tx_credit--;
    }
    return result;
}

static bool tlvs_valid(const uint8_t *tlvs, uint16_t len)
{
    uint16_t offset = 0u;
    while (offset < len) {
        if ((uint16_t)(len - offset) < 2u) {
            return false;
        }
        const uint8_t value_len = tlvs[offset + 1u];
        offset = (uint16_t)(offset + 2u);
        if (value_len > (uint16_t)(len - offset)) {
            return false;
        }
        offset = (uint16_t)(offset + value_len);
    }
    return true;
}

static bool contract_id_valid(const uint8_t *contract_id, uint8_t len)
{
    bool segment_start = true;
    if (len == 0u || len > UARTLINK_SERVICE_CONTRACT_ID_MAX_LEN) {
        return false;
    }
    for (uint8_t i = 0u; i < len; i++) {
        const uint8_t ch = contract_id[i];
        const bool lower = ch >= (uint8_t)'a' && ch <= (uint8_t)'z';
        const bool digit = ch >= (uint8_t)'0' && ch <= (uint8_t)'9';
        if (segment_start) {
            if (!lower && !digit) {
                return false;
            }
            segment_start = false;
        } else if (ch == (uint8_t)'.') {
            segment_start = true;
        } else if (!lower && !digit && ch != (uint8_t)'_') {
            return false;
        }
    }
    return !segment_start;
}

static int malformed(uartlink_initiator_fixture_t *fixture)
{
    fault_if_active(fixture);
    return UARTLINK_ERR_MALFORMED_MANAGEMENT;
}

static int handle_management(uartlink_initiator_fixture_t *fixture,
                             const uartlink_frame_t *frame)
{
    const uint8_t *payload = frame->payload;
    const uint16_t len = frame->payload_len;
    if (len < 2u) {
        return malformed(fixture);
    }
    switch ((uartlink_link_op_t)payload[0]) {
    case UARTLINK_LINK_OP_ESTABLISH_REPLY:
        if (fixture->pending != UARTLINK_FIXTURE_PENDING_ESTABLISH ||
            len != 6u || payload[1] != fixture->pending_transaction_id) {
            return malformed(fixture);
        }
        fixture->last_establish_status = payload[2];
        fixture->last_reported_version = payload[3];
        fixture->last_reported_mtu = read_le16(&payload[4]);
        if (payload[2] == UARTLINK_ESTABLISH_ACCEPTED) {
            if (payload[3] < fixture->offered_min_version ||
                payload[3] > fixture->offered_max_version ||
                fixture->last_reported_mtu < UARTLINK_LINK_V1_MIN_MTU ||
                fixture->last_reported_mtu > fixture->offered_max_mtu) {
                return malformed(fixture);
            }
            fixture->active = true;
            fixture->active_link_version = payload[3];
            fixture->negotiated_payload = fixture->last_reported_mtu;
            fixture->parser.max_payload_len = fixture->negotiated_payload;
        }
        clear_pending(fixture);
        return UARTLINK_OK;

    case UARTLINK_LINK_OP_SERVICE_COUNT:
        if (!fixture->active ||
            fixture->pending != UARTLINK_FIXTURE_PENDING_SERVICE_COUNT ||
            len < 3u || payload[1] != fixture->pending_transaction_id ||
            !tlvs_valid(&payload[3], (uint16_t)(len - 3u))) {
            return malformed(fixture);
        }
        fixture->service_count_known = true;
        fixture->service_count = payload[2];
        clear_pending(fixture);
        return UARTLINK_OK;

    case UARTLINK_LINK_OP_SERVICE_DESCRIPTOR: {
        if (!fixture->active ||
            fixture->pending != UARTLINK_FIXTURE_PENDING_SERVICE_DESCRIPTOR ||
            len < 8u || payload[1] != fixture->pending_transaction_id ||
            payload[2] != fixture->pending_descriptor_ordinal ||
            !fixture->service_count_known || payload[2] >= fixture->service_count ||
            payload[2] >= UARTLINK_FIXTURE_MAX_SERVICES || payload[3] == 0u ||
            len != (uint16_t)(7u + payload[6]) ||
            !contract_id_valid(&payload[7], payload[6]) ||
            (payload[4] == 0u && payload[5] != 0u)) {
            return malformed(fixture);
        }
        const uint8_t ordinal = payload[2];
        for (uint8_t i = 0u; i < UARTLINK_FIXTURE_MAX_SERVICES; i++) {
            if (i != ordinal && fixture->descriptor_present[i] &&
                fixture->descriptors[i].handle == payload[3]) {
                return malformed(fixture);
            }
        }
        uartlink_service_descriptor_t *descriptor = &fixture->descriptors[ordinal];
        descriptor->handle = payload[3];
        descriptor->major = payload[4];
        descriptor->minor = payload[5];
        descriptor->contract_id_len = payload[6];
        memcpy(descriptor->contract_id, &payload[7], payload[6]);
        fixture->descriptor_present[ordinal] = true;
        clear_pending(fixture);
        return UARTLINK_OK;
    }

    case UARTLINK_LINK_OP_CREDIT_UPDATE: {
        if (!fixture->active || len != 4u || payload[1] != 0u ||
            payload[2] == 0u || payload[3] > 127u) {
            return malformed(fixture);
        }
        const int index = find_binding(fixture, payload[2]);
        if (index < 0) {
            if (payload[3] < fixture->pending_tx_credit[payload[2]]) {
                return malformed(fixture);
            }
            fixture->pending_tx_credit[payload[2]] = payload[3];
            return UARTLINK_OK;
        }
        if (payload[3] < fixture->bindings[index].tx_credit) {
            return malformed(fixture);
        }
        fixture->bindings[index].tx_credit = payload[3];
        return UARTLINK_OK;
    }

    case UARTLINK_LINK_OP_BOOT_NOTICE:
        if (len != 2u || payload[1] != 0u) {
            return malformed(fixture);
        }
        clear_session(fixture);
        clear_pending(fixture);
        fixture->faulted = false;
        fixture->boot_notices++;
        return UARTLINK_OK;

    default:
        return malformed(fixture);
    }
}

int uartlink_initiator_fixture_receive_byte(uartlink_initiator_fixture_t *fixture,
                                            uint8_t byte)
{
    if (fixture == NULL) {
        return UARTLINK_ERR_BAD_ARGUMENT;
    }
    if (fixture->faulted) {
        return UARTLINK_ERR_LINK_FAULT;
    }
    uartlink_frame_t frame;
    bool ready = false;
    const int result = uartlink_feed_frame_parser(&fixture->parser, byte,
                                                   &frame, &ready);
    if (result != UARTLINK_OK) {
        fault_if_active(fixture);
        return result;
    }
    if (!ready) {
        return UARTLINK_OK;
    }
    if (frame.service == UARTLINK_SERVICE_LINK_MANAGEMENT) {
        return handle_management(fixture, &frame);
    }
    if (!fixture->active) {
        return UARTLINK_ERR_NOT_ACTIVE;
    }
    const int index = find_binding(fixture, frame.service);
    if (index < 0) {
        fault_if_active(fixture);
        return UARTLINK_ERR_UNKNOWN_SERVICE;
    }
    if (fixture->rx_pending || fixture->bindings[index].rx_credit == 0u) {
        fault_if_active(fixture);
        return UARTLINK_ERR_NO_CREDIT;
    }
    fixture->bindings[index].rx_credit--;
    fixture->rx_pending = true;
    fixture->rx_service = frame.service;
    fixture->rx_payload_len = frame.payload_len;
    memcpy(fixture->rx_payload, frame.payload, frame.payload_len);
    return UARTLINK_OK;
}

uint8_t uartlink_initiator_fixture_get_tx_credit(
    const uartlink_initiator_fixture_t *fixture, uint8_t service)
{
    const int index = fixture == NULL ? -1 : find_binding(fixture, service);
    return index < 0 ? 0u : fixture->bindings[index].tx_credit;
}

bool uartlink_initiator_fixture_take_rx(
    uartlink_initiator_fixture_t *fixture, uint8_t *service,
    uint8_t *out, size_t out_capacity, uint16_t *out_len)
{
    if (fixture == NULL || service == NULL || out == NULL || out_len == NULL ||
        !fixture->rx_pending || out_capacity < fixture->rx_payload_len) {
        return false;
    }
    *service = fixture->rx_service;
    *out_len = fixture->rx_payload_len;
    memcpy(out, fixture->rx_payload, fixture->rx_payload_len);
    fixture->rx_pending = false;
    fixture->rx_payload_len = 0u;
    return true;
}

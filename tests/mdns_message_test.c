#include "mdnsmessage.h"

#include <assert.h>
#include <string.h>

#define HOST_NAME "bccam-163b68.local"
#define INSTANCE_NAME "bccam-163b68._bccam._udp.local"

#define TYPE_A 1U
#define TYPE_PTR 12U
#define TYPE_TXT 16U
#define TYPE_AAAA 28U
#define TYPE_SRV 33U
#define TYPE_NSEC 47U
#define TYPE_ANY 255U
#define CLASS_IN 1U
#define CLASS_QU 0x8001U
#define CLASS_FLUSH 0x8001U

typedef struct {
    uint8_t data[512];
    size_t len;
} message_t;

typedef struct {
    char name[256];
    uint16_t type;
    uint16_t dns_class;
    uint32_t ttl;
    size_t data;
    uint16_t data_len;
} record_t;

static mdnsmessage_host_t s_host;

static void put_u16(message_t *message, uint16_t value)
{
    message->data[message->len++] = (uint8_t)(value >> 8);
    message->data[message->len++] = (uint8_t)value;
}

static void put_u32(message_t *message, uint32_t value)
{
    put_u16(message, (uint16_t)(value >> 16));
    put_u16(message, (uint16_t)value);
}

static void put_bytes(message_t *message, const void *data, size_t len)
{
    memcpy(&message->data[message->len], data, len);
    message->len += len;
}

static void put_name(message_t *message, const char *name)
{
    while (*name != '\0') {
        const char *dot = strchr(name, '.');
        const size_t len = (dot != NULL) ? (size_t)(dot - name) : strlen(name);

        message->data[message->len++] = (uint8_t)len;
        put_bytes(message, name, len);
        name += len;
        if (*name == '.') {
            name++;
        }
    }
    message->data[message->len++] = 0U;
}

static void put_header(message_t *message, uint16_t id, uint16_t flags, uint16_t questions,
                       uint16_t answers)
{
    message->len = 0U;
    put_u16(message, id);
    put_u16(message, flags);
    put_u16(message, questions);
    put_u16(message, answers);
    put_u16(message, 0U);
    put_u16(message, 0U);
}

static void put_question(message_t *message, const char *name, uint16_t type, uint16_t dns_class)
{
    put_name(message, name);
    put_u16(message, type);
    put_u16(message, dns_class);
}

static void put_ptr_answer(message_t *message, const char *name, const char *target, uint32_t ttl)
{
    put_name(message, name);
    put_u16(message, TYPE_PTR);
    put_u16(message, CLASS_IN);
    put_u32(message, ttl);
    const size_t data_len = message->len;
    put_u16(message, 0U);
    put_name(message, target);
    message->data[data_len + 1U] = (uint8_t)(message->len - data_len - 2U);
}

static void put_a_answer(message_t *message, const char *name, const uint8_t address[4],
                         uint32_t ttl)
{
    put_name(message, name);
    put_u16(message, TYPE_A);
    put_u16(message, CLASS_FLUSH);
    put_u32(message, ttl);
    put_u16(message, 4U);
    put_bytes(message, address, 4U);
}

static bool read_query(const message_t *message, mdnsmessage_query_t *query)
{
    return mdnsmessage_read_query(&s_host, message->data, message->len, query);
}

static uint16_t read_u16(const message_t *message, size_t offset)
{
    return (uint16_t)((message->data[offset] << 8) | message->data[offset + 1U]);
}

/* Reads an uncompressed name, which is all the responder writes */
static size_t read_name(const message_t *message, size_t offset, char *name)
{
    size_t len = 0U;

    while (message->data[offset] != 0U) {
        const uint8_t label_len = message->data[offset++];
        assert(label_len <= 63U);
        if (len > 0U) {
            name[len++] = '.';
        }
        memcpy(&name[len], &message->data[offset], label_len);
        len += label_len;
        offset += label_len;
    }
    name[len] = '\0';
    return offset + 1U;
}

/* Reads every record of a response, which must end exactly after the last one */
static size_t read_records(const message_t *message, record_t *records, size_t max_records)
{
    assert(message->len >= 12U);
    size_t offset = 12U;
    const size_t questions = read_u16(message, 4U);
    for (size_t i = 0U; i < questions; i++) {
        char name[256];
        offset = read_name(message, offset, name) + 4U;
    }

    const size_t count = (size_t)read_u16(message, 6U) + read_u16(message, 8U) +
                         read_u16(message, 10U);
    assert(count <= max_records);
    for (size_t i = 0U; i < count; i++) {
        record_t *record = &records[i];
        offset = read_name(message, offset, record->name);
        record->type = read_u16(message, offset);
        record->dns_class = read_u16(message, offset + 2U);
        record->ttl = ((uint32_t)read_u16(message, offset + 4U) << 16) |
                      read_u16(message, offset + 6U);
        record->data_len = read_u16(message, offset + 8U);
        record->data = offset + 10U;
        offset = record->data + record->data_len;
        assert(offset <= message->len);
    }
    assert(offset == message->len);
    return count;
}

static void write_response(uint32_t answers, uint32_t additionals, const message_t *legacy_query,
                           size_t questions_end, message_t *response)
{
    response->len = mdnsmessage_write_response(&s_host, answers, additionals,
                                                legacy_query ? legacy_query->data : NULL,
                                                questions_end, response->data,
                                                sizeof(response->data));
    assert(response->len > 0U);
}

static void setup(void)
{
    mdnsmessage_host_init(&s_host, "bccam-163b68", 5005U);
    s_host.address[0] = 192U;
    s_host.address[1] = 168U;
    s_host.address[2] = 1U;
    s_host.address[3] = 250U;
}

static void test_host_is_named_after_its_hostname(void)
{
    assert(strcmp(s_host.host_name, HOST_NAME) == 0);
    assert(strcmp(s_host.instance_name, INSTANCE_NAME) == 0);
}

static void test_hostname_is_lowered_and_cut(void)
{
    mdnsmessage_host_t host;
    char label[MDNSMESSAGE_LABEL_MAX_LEN + 2U];

    mdnsmessage_host_init(&host, "Lab-Cam", 5005U);
    assert(strcmp(host.host_name, "lab-cam.local") == 0);
    assert(strcmp(host.instance_name, "lab-cam._bccam._udp.local") == 0);

    memset(label, 'a', sizeof(label) - 1U);
    label[sizeof(label) - 1U] = '\0';
    mdnsmessage_host_init(&host, label, 5005U);
    assert(strlen(host.host_name) == MDNSMESSAGE_LABEL_MAX_LEN + sizeof(".local") - 1U);
}

static void test_address_query_is_answered_with_no_ipv6_address(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, HOST_NAME, TYPE_A, CLASS_IN);

    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_A);
    assert(query.additionals == MDNSMESSAGE_HOST_NSEC);
    assert(!query.unicast);
    assert(query.questions_end == message.len);
}

static void test_ipv6_query_is_answered_with_nsec_and_address(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, HOST_NAME, TYPE_AAAA, CLASS_IN);

    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_HOST_NSEC);
    assert(query.additionals == MDNSMESSAGE_A);
}

static void test_names_match_whatever_their_case(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, "BCCam-163B68.Local", TYPE_A, CLASS_IN);

    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_A);
}

static void test_browse_gets_the_whole_service(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, "_bccam._udp.local", TYPE_PTR, CLASS_IN);

    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_SERVICE_PTR);
    assert(query.additionals == (MDNSMESSAGE_SRV | MDNSMESSAGE_TXT | MDNSMESSAGE_A |
                                 MDNSMESSAGE_HOST_NSEC));
}

static void test_service_types_are_enumerated(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, "_services._dns-sd._udp.local", TYPE_PTR, CLASS_IN);

    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_SERVICES_PTR);
    assert(query.additionals == 0U);
}

static void test_instance_queries(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, INSTANCE_NAME, TYPE_SRV, CLASS_IN);
    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_SRV);
    assert(query.additionals == (MDNSMESSAGE_A | MDNSMESSAGE_HOST_NSEC));

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, INSTANCE_NAME, TYPE_ANY, CLASS_IN);
    assert(read_query(&message, &query));
    assert(query.answers == (MDNSMESSAGE_SRV | MDNSMESSAGE_TXT));

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, INSTANCE_NAME, TYPE_AAAA, CLASS_IN);
    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_INSTANCE_NSEC);
    assert(query.additionals == 0U);
}

static void test_other_names_and_types_are_not_answered(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, "bccam-000000.local", TYPE_A, CLASS_IN);
    assert(!read_query(&message, &query));

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, "_bccam._udp.local", TYPE_SRV, CLASS_IN);
    assert(!read_query(&message, &query));

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, HOST_NAME, TYPE_A, 3U); /* Chaos class */
    assert(!read_query(&message, &query));
}

static void test_responses_other_opcodes_and_error_codes_are_ignored(void)
{
    static const uint16_t flags[] = { 0x8400U, 0x2000U, 0x0003U };
    message_t message;
    mdnsmessage_query_t query;

    for (size_t i = 0U; i < sizeof(flags) / sizeof(flags[0]); i++) {
        put_header(&message, 0U, flags[i], 1U, 0U);
        put_question(&message, HOST_NAME, TYPE_A, CLASS_IN);
        assert(!read_query(&message, &query));
    }
}

static void test_unicast_only_when_every_answered_question_asks(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, HOST_NAME, TYPE_A, CLASS_QU);
    assert(read_query(&message, &query));
    assert(query.unicast);

    /* A QU question for someone else does not count */
    put_header(&message, 0U, 0U, 2U, 0U);
    put_question(&message, "other.local", TYPE_A, CLASS_QU);
    put_question(&message, HOST_NAME, TYPE_A, CLASS_IN);
    assert(read_query(&message, &query));
    assert(!query.unicast);
}

static void test_compressed_question_names_are_followed(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 2U, 0U);
    put_question(&message, "_bccam._udp.local", TYPE_PTR, CLASS_IN);
    /* bccam-163b68 followed by a pointer to "local" in the first question */
    const uint8_t second[] = { 12U, 'b', 'c', 'c', 'a', 'm', '-', '1', '6', '3', 'b', '6', '8',
                               0xC0U, 12U + 7U + 5U };
    put_bytes(&message, second, sizeof(second));
    put_u16(&message, TYPE_A);
    put_u16(&message, CLASS_IN);

    assert(read_query(&message, &query));
    assert(query.answers == (MDNSMESSAGE_SERVICE_PTR | MDNSMESSAGE_A));
    assert(query.questions_end == message.len);
}

static void test_known_answers_with_half_their_ttl_are_left_out(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 1U);
    put_question(&message, "_bccam._udp.local", TYPE_PTR, CLASS_IN);
    put_ptr_answer(&message, "_bccam._udp.local", INSTANCE_NAME, 2250U);
    assert(!read_query(&message, &query));

    /* Under half the TTL, the asker needs it again */
    put_header(&message, 0U, 0U, 1U, 1U);
    put_question(&message, "_bccam._udp.local", TYPE_PTR, CLASS_IN);
    put_ptr_answer(&message, "_bccam._udp.local", INSTANCE_NAME, 2249U);
    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_SERVICE_PTR);

    /* Another deck's instance is not this one */
    put_header(&message, 0U, 0U, 1U, 1U);
    put_question(&message, "_bccam._udp.local", TYPE_PTR, CLASS_IN);
    put_ptr_answer(&message, "_bccam._udp.local", "bccam-000000._bccam._udp.local", 4500U);
    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_SERVICE_PTR);
}

static void test_known_answers_also_trim_additionals(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 1U);
    put_question(&message, INSTANCE_NAME, TYPE_SRV, CLASS_IN);
    put_a_answer(&message, HOST_NAME, s_host.address, 120U);
    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_SRV);
    assert(query.additionals == MDNSMESSAGE_HOST_NSEC);

    /* An old address is not a known answer */
    const uint8_t old_address[] = { 192U, 168U, 1U, 7U };
    put_header(&message, 0U, 0U, 1U, 1U);
    put_question(&message, HOST_NAME, TYPE_A, CLASS_IN);
    put_a_answer(&message, HOST_NAME, old_address, 120U);
    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_A);
}

static void test_malformed_queries_are_dropped(void)
{
    message_t message;
    mdnsmessage_query_t query;

    /* Shorter than a header */
    put_header(&message, 0U, 0U, 1U, 0U);
    message.len = 11U;
    assert(!read_query(&message, &query));

    /* A question cut off in its type */
    put_header(&message, 0U, 0U, 1U, 0U);
    put_question(&message, HOST_NAME, TYPE_A, CLASS_IN);
    message.len -= 3U;
    assert(!read_query(&message, &query));

    /* More questions than there are */
    put_header(&message, 0U, 0U, 2U, 0U);
    put_question(&message, HOST_NAME, TYPE_A, CLASS_IN);
    assert(!read_query(&message, &query));

    /* A label running past the end */
    put_header(&message, 0U, 0U, 1U, 0U);
    const uint8_t long_label[] = { 40U, 'b', 'c' };
    put_bytes(&message, long_label, sizeof(long_label));
    assert(!read_query(&message, &query));

    /* A label over 63 bytes, which is not a pointer either */
    put_header(&message, 0U, 0U, 1U, 0U);
    const uint8_t bad_label[] = { 0x40U, 'b', 0U, 0U, 1U, 0U, 1U };
    put_bytes(&message, bad_label, sizeof(bad_label));
    assert(!read_query(&message, &query));

    /* A pointer to itself */
    put_header(&message, 0U, 0U, 1U, 0U);
    const uint8_t loop[] = { 0xC0U, 12U, 0U, 1U, 0U, 1U };
    put_bytes(&message, loop, sizeof(loop));
    assert(!read_query(&message, &query));

    /* A pointer past the end */
    put_header(&message, 0U, 0U, 1U, 0U);
    const uint8_t outside[] = { 0xC1U, 0U, 0U, 1U, 0U, 1U };
    put_bytes(&message, outside, sizeof(outside));
    assert(!read_query(&message, &query));

    /* A name longer than 255 bytes */
    put_header(&message, 0U, 0U, 1U, 0U);
    for (size_t i = 0U; i < 5U; i++) {
        uint8_t label[64];
        label[0] = 63U;
        memset(&label[1], 'a', 63U);
        put_bytes(&message, label, sizeof(label));
    }
    put_bytes(&message, (const uint8_t[]){ 0U, 0U, 1U, 0U, 1U }, 5U);
    assert(!read_query(&message, &query));
}

static void test_known_answer_running_past_the_end_still_answers(void)
{
    message_t message;
    mdnsmessage_query_t query;

    put_header(&message, 0U, 0U, 1U, 1U);
    put_question(&message, HOST_NAME, TYPE_A, CLASS_IN);
    put_a_answer(&message, HOST_NAME, s_host.address, 120U);
    message.len -= 2U;

    assert(read_query(&message, &query));
    assert(query.answers == MDNSMESSAGE_A);
}

static void test_response_holds_the_records_asked_for(void)
{
    message_t response;
    record_t records[8];
    char target[256];

    write_response(MDNSMESSAGE_SERVICE_PTR,
                   MDNSMESSAGE_SRV | MDNSMESSAGE_TXT | MDNSMESSAGE_A | MDNSMESSAGE_HOST_NSEC,
                   NULL, 0U, &response);

    assert(read_u16(&response, 0U) == 0U);       /* ID */
    assert(read_u16(&response, 2U) == 0x8400U);  /* Authoritative response */
    assert(read_u16(&response, 4U) == 0U);       /* Questions */
    assert(read_u16(&response, 6U) == 1U);       /* Answers */
    assert(read_u16(&response, 10U) == 4U);      /* Additionals */
    assert(read_records(&response, records, 8U) == 5U);

    assert(strcmp(records[0].name, "_bccam._udp.local") == 0);
    assert(records[0].type == TYPE_PTR);
    assert(records[0].dns_class == CLASS_IN); /* Shared, so no cache flush */
    assert(records[0].ttl == 4500U);
    read_name(&response, records[0].data, target);
    assert(strcmp(target, INSTANCE_NAME) == 0);

    assert(strcmp(records[1].name, INSTANCE_NAME) == 0);
    assert(records[1].type == TYPE_SRV);
    assert(records[1].dns_class == CLASS_FLUSH);
    assert(records[1].ttl == 120U);
    assert(read_u16(&response, records[1].data + 4U) == 5005U);
    read_name(&response, records[1].data + 6U, target);
    assert(strcmp(target, HOST_NAME) == 0);

    assert(records[2].type == TYPE_TXT);
    assert(records[2].data_len == 1U && response.data[records[2].data] == 0U);

    assert(strcmp(records[3].name, HOST_NAME) == 0);
    assert(records[3].type == TYPE_A);
    assert(records[3].dns_class == CLASS_FLUSH);
    assert(memcmp(&response.data[records[3].data], s_host.address, 4U) == 0);

    /* Its own name next, then window 0 with only A set */
    assert(strcmp(records[4].name, HOST_NAME) == 0);
    assert(records[4].type == TYPE_NSEC);
    assert(records[4].dns_class == CLASS_FLUSH);
    assert(records[4].ttl == 120U);
    const size_t types = read_name(&response, records[4].data, target);
    assert(strcmp(target, HOST_NAME) == 0);
    const uint8_t host_types[] = { 0U, 1U, 0x40U };
    assert(records[4].data + records[4].data_len == types + sizeof(host_types));
    assert(memcmp(&response.data[types], host_types, sizeof(host_types)) == 0);
}

static void test_instance_nsec_lists_srv_and_txt(void)
{
    message_t response;
    record_t records[1];
    char target[256];

    write_response(MDNSMESSAGE_INSTANCE_NSEC, 0U, NULL, 0U, &response);

    assert(read_records(&response, records, 1U) == 1U);
    assert(strcmp(records[0].name, INSTANCE_NAME) == 0);
    assert(records[0].type == TYPE_NSEC);
    const size_t types = read_name(&response, records[0].data, target);
    const uint8_t instance_types[] = { 0U, 5U, 0U, 0U, 0x80U, 0U, 0x40U };
    assert(records[0].data + records[0].data_len == types + sizeof(instance_types));
    assert(memcmp(&response.data[types], instance_types, sizeof(instance_types)) == 0);
}

static void test_announcement_fits_and_holds_every_record(void)
{
    message_t response;
    record_t records[8];

    write_response(MDNSMESSAGE_ANNOUNCED, 0U, NULL, 0U, &response);

    assert(read_u16(&response, 6U) == 5U);
    assert(read_records(&response, records, 8U) == 5U);
    assert(strcmp(records[0].name, "_services._dns-sd._udp.local") == 0);
}

static void test_legacy_response_repeats_the_query(void)
{
    message_t message;
    message_t response;
    mdnsmessage_query_t query;
    record_t records[2];

    put_header(&message, 0x1234U, 0x0100U, 1U, 0U); /* Recursion desired, as resolvers do */
    put_question(&message, HOST_NAME, TYPE_A, CLASS_IN);
    assert(read_query(&message, &query));

    write_response(query.answers, query.additionals, &message, query.questions_end, &response);

    assert(read_u16(&response, 0U) == 0x1234U);
    assert(read_u16(&response, 4U) == 1U);
    assert(memcmp(&response.data[12], &message.data[12], query.questions_end - 12U) == 0);
    assert(read_records(&response, records, 2U) == 2U);
    assert(records[0].type == TYPE_A);
    assert(records[0].dns_class == CLASS_IN); /* No cache flush */
    assert(records[0].ttl == 10U);
    assert(records[1].type == TYPE_NSEC);
    assert(records[1].ttl == 10U);
}

static void test_response_that_does_not_fit_is_not_written(void)
{
    uint8_t response[100];

    assert(mdnsmessage_write_response(&s_host, MDNSMESSAGE_ANNOUNCED, 0U, NULL, 0U, response,
                                      sizeof(response)) == 0U);
}

int main(void)
{
    setup();

    test_host_is_named_after_its_hostname();
    test_hostname_is_lowered_and_cut();
    test_address_query_is_answered_with_no_ipv6_address();
    test_ipv6_query_is_answered_with_nsec_and_address();
    test_names_match_whatever_their_case();
    test_browse_gets_the_whole_service();
    test_service_types_are_enumerated();
    test_instance_queries();
    test_other_names_and_types_are_not_answered();
    test_responses_other_opcodes_and_error_codes_are_ignored();
    test_unicast_only_when_every_answered_question_asks();
    test_compressed_question_names_are_followed();
    test_known_answers_with_half_their_ttl_are_left_out();
    test_known_answers_also_trim_additionals();
    test_malformed_queries_are_dropped();
    test_known_answer_running_past_the_end_still_answers();
    test_response_holds_the_records_asked_for();
    test_instance_nsec_lists_srv_and_txt();
    test_announcement_fits_and_holds_every_record();
    test_legacy_response_repeats_the_query();
    test_response_that_does_not_fit_is_not_written();

    return 0;
}

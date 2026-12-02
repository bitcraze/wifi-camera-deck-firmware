#include "mdnsmessage.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* RFC 6762 section 10: 120 s for records with a host name, 75 min otherwise */
#define MDNSMESSAGE_HOST_TTL 120U
#define MDNSMESSAGE_SERVICE_TTL 4500U
/* RFC 6762 section 6.7: at most 10 s in answers to legacy unicast queries */
#define MDNSMESSAGE_LEGACY_TTL 10U

#define DNS_HEADER_SIZE 12U
#define DNS_QUESTION_FIELDS_SIZE 4U /* Type and class */
#define DNS_RECORD_FIELDS_SIZE 10U  /* Type, class, TTL and data length */
#define DNS_SRV_FIELDS_SIZE 6U      /* Priority, weight and port */
#define DNS_FLAG_RESPONSE 0x8000U
#define DNS_FLAG_AUTHORITATIVE 0x0400U
#define DNS_OPCODE_MASK 0x7800U
#define DNS_RCODE_MASK 0x000FU
#define DNS_TYPE_A 1U
#define DNS_TYPE_PTR 12U
#define DNS_TYPE_TXT 16U
#define DNS_TYPE_SRV 33U
#define DNS_TYPE_NSEC 47U
#define DNS_TYPE_ANY 255U
#define DNS_CLASS_IN 1U
#define DNS_CLASS_ANY 255U
/* Top class bit: unicast response wanted in questions, cache flush in records */
#define DNS_CLASS_FLAG 0x8000U
#define DNS_POINTER 0xC0U
#define DNS_MAX_POINTERS 16U
#define DNS_MAX_LABEL_LEN 63U
#define DNS_MAX_NAME_LEN 255U

typedef struct {
    uint8_t *data;
    size_t size;
    size_t len;
    bool overflow;
} writer_t;

/*
 * NSEC type bitmaps (RFC 6762 section 6.1): window 0, the bitmap length, then
 * type N as bit 7 - N % 8 of bitmap byte N / 8
 */
static const uint8_t s_host_types[] = { 0U, 1U, 0x40U };                         /* A */
static const uint8_t s_instance_types[] = { 0U, 5U, 0U, 0U, 0x80U, 0U, 0x40U }; /* TXT, SRV */

static uint16_t read_u16(const uint8_t *data)
{
    return (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
}

static uint32_t read_u32(const uint8_t *data)
{
    return ((uint32_t)read_u16(data) << 16) | read_u16(&data[2]);
}

/*
 * Reads the possibly compressed name at *offset as lowercase dotted text and
 * moves *offset past it
 */
static bool read_name(const uint8_t *message, size_t message_len, size_t *offset,
                      char *name, size_t name_size)
{
    size_t position = *offset;
    size_t name_len = 0;
    size_t pointers = 0;
    bool jumped = false;

    while (true) {
        if (position >= message_len) {
            return false;
        }

        const uint8_t label_len = message[position];
        if ((label_len & DNS_POINTER) == DNS_POINTER) {
            if (position + 1U >= message_len || ++pointers > DNS_MAX_POINTERS) {
                return false;
            }
            if (!jumped) {
                *offset = position + 2U;
                jumped = true;
            }
            position = ((size_t)(label_len & ~DNS_POINTER) << 8) | message[position + 1U];
            continue;
        }

        if (label_len > DNS_MAX_LABEL_LEN) {
            return false;
        }
        position++;
        if (label_len == 0U) {
            break;
        }
        /* Room for a separator, the label and the terminator */
        if (label_len > message_len - position || name_len + 1U + label_len >= name_size) {
            return false;
        }

        if (name_len > 0U) {
            name[name_len++] = '.';
        }
        for (size_t i = 0; i < label_len; i++) {
            name[name_len++] = (char)tolower(message[position + i]);
        }
        position += label_len;
    }

    name[name_len] = '\0';
    if (!jumped) {
        *offset = position;
    }
    return true;
}

static void put_bytes(writer_t *writer, const void *data, size_t len)
{
    if (writer->overflow || len > writer->size - writer->len) {
        writer->overflow = true;
        return;
    }

    memcpy(&writer->data[writer->len], data, len);
    writer->len += len;
}

static void put_u8(writer_t *writer, uint8_t value)
{
    put_bytes(writer, &value, sizeof(value));
}

static void put_u16(writer_t *writer, uint16_t value)
{
    const uint8_t bytes[] = { (uint8_t)(value >> 8), (uint8_t)value };

    put_bytes(writer, bytes, sizeof(bytes));
}

static void put_u32(writer_t *writer, uint32_t value)
{
    put_u16(writer, (uint16_t)(value >> 16));
    put_u16(writer, (uint16_t)value);
}

/* Writes dotted text as uncompressed labels, none of them over 63 bytes */
static void put_name(writer_t *writer, const char *name)
{
    while (*name != '\0') {
        const char *dot = strchr(name, '.');
        const size_t label_len = (dot != NULL) ? (size_t)(dot - name) : strlen(name);

        put_u8(writer, (uint8_t)label_len);
        put_bytes(writer, name, label_len);
        name += label_len;
        if (*name == '.') {
            name++;
        }
    }
    put_u8(writer, 0U);
}

static uint32_t record_ttl(mdnsmessage_record_t record)
{
    switch (record) {
        case MDNSMESSAGE_SRV:
        case MDNSMESSAGE_A:
        case MDNSMESSAGE_HOST_NSEC:
        case MDNSMESSAGE_INSTANCE_NSEC: {
            return MDNSMESSAGE_HOST_TTL;
        }
        default: {
            return MDNSMESSAGE_SERVICE_TTL;
        }
    }
}

/* Writes a record up to its data, returns where its data length goes */
static size_t put_record_header(writer_t *writer, const char *name, uint16_t type,
                                bool unique, uint32_t ttl, bool legacy)
{
    uint16_t dns_class = DNS_CLASS_IN;

    /* Legacy resolvers know neither the cache flush bit nor long TTLs */
    if (legacy) {
        ttl = (ttl < MDNSMESSAGE_LEGACY_TTL) ? ttl : MDNSMESSAGE_LEGACY_TTL;
    } else if (unique) {
        dns_class |= DNS_CLASS_FLAG;
    }

    put_name(writer, name);
    put_u16(writer, type);
    put_u16(writer, dns_class);
    put_u32(writer, ttl);

    const size_t data_len_offset = writer->len;
    put_u16(writer, 0U);
    return data_len_offset;
}

static void put_record(writer_t *writer, const mdnsmessage_host_t *host,
                       mdnsmessage_record_t record, bool legacy)
{
    const uint32_t ttl = record_ttl(record);
    size_t data_len_offset;

    switch (record) {
        case MDNSMESSAGE_SERVICES_PTR: {
            data_len_offset = put_record_header(writer, MDNSMESSAGE_SERVICES_NAME, DNS_TYPE_PTR,
                                                false, ttl, legacy);
            put_name(writer, MDNSMESSAGE_SERVICE_NAME);
        } break;
        case MDNSMESSAGE_SERVICE_PTR: {
            data_len_offset = put_record_header(writer, MDNSMESSAGE_SERVICE_NAME, DNS_TYPE_PTR,
                                                false, ttl, legacy);
            put_name(writer, host->instance_name);
        } break;
        case MDNSMESSAGE_SRV: {
            data_len_offset = put_record_header(writer, host->instance_name, DNS_TYPE_SRV, true,
                                                ttl, legacy);
            put_u16(writer, 0U); /* Priority */
            put_u16(writer, 0U); /* Weight */
            put_u16(writer, host->service_port);
            put_name(writer, host->host_name);
        } break;
        case MDNSMESSAGE_TXT: {
            data_len_offset = put_record_header(writer, host->instance_name, DNS_TYPE_TXT, true,
                                                ttl, legacy);
            /* No keys, which RFC 6763 section 6.1 spells as one empty string */
            put_u8(writer, 0U);
        } break;
        case MDNSMESSAGE_A: {
            data_len_offset = put_record_header(writer, host->host_name, DNS_TYPE_A, true, ttl,
                                                legacy);
            put_bytes(writer, host->address, sizeof(host->address));
        } break;
        case MDNSMESSAGE_HOST_NSEC: {
            /* The next domain name is the record's own (RFC 6762 section 6.1) */
            data_len_offset = put_record_header(writer, host->host_name, DNS_TYPE_NSEC, true, ttl,
                                                legacy);
            put_name(writer, host->host_name);
            put_bytes(writer, s_host_types, sizeof(s_host_types));
        } break;
        case MDNSMESSAGE_INSTANCE_NSEC: {
            data_len_offset = put_record_header(writer, host->instance_name, DNS_TYPE_NSEC, true,
                                                ttl, legacy);
            put_name(writer, host->instance_name);
            put_bytes(writer, s_instance_types, sizeof(s_instance_types));
        } break;
        default: {
            return;
        }
    }

    if (!writer->overflow) {
        const size_t data_len = writer->len - data_len_offset - sizeof(uint16_t);
        writer->data[data_len_offset] = (uint8_t)(data_len >> 8);
        writer->data[data_len_offset + 1U] = (uint8_t)data_len;
    }
}

static uint16_t count_records(uint32_t records)
{
    uint16_t count = 0U;

    for (uint32_t i = 0U; i < MDNSMESSAGE_RECORD_COUNT; i++) {
        if ((records & (1UL << i)) != 0U) {
            count++;
        }
    }
    return count;
}

static void put_records(writer_t *writer, const mdnsmessage_host_t *host, uint32_t records,
                        bool legacy)
{
    for (uint32_t i = 0U; i < MDNSMESSAGE_RECORD_COUNT; i++) {
        if ((records & (1UL << i)) != 0U) {
            put_record(writer, host, (mdnsmessage_record_t)(1UL << i), legacy);
        }
    }
}

static uint32_t match_question(const mdnsmessage_host_t *host, const char *name, uint16_t type)
{
    const bool any = type == DNS_TYPE_ANY;
    uint32_t records = 0U;

    if (strcmp(name, MDNSMESSAGE_SERVICES_NAME) == 0 && (any || type == DNS_TYPE_PTR)) {
        records |= MDNSMESSAGE_SERVICES_PTR;
    }
    if (strcmp(name, MDNSMESSAGE_SERVICE_NAME) == 0 && (any || type == DNS_TYPE_PTR)) {
        records |= MDNSMESSAGE_SERVICE_PTR;
    }
    /* The host and instance names are the deck's alone, so it can say what they lack */
    if (strcmp(name, host->instance_name) == 0) {
        if (any || type == DNS_TYPE_SRV) {
            records |= MDNSMESSAGE_SRV;
        }
        if (any || type == DNS_TYPE_TXT) {
            records |= MDNSMESSAGE_TXT;
        }
        if (!any && type != DNS_TYPE_SRV && type != DNS_TYPE_TXT) {
            records |= MDNSMESSAGE_INSTANCE_NSEC;
        }
    }
    if (strcmp(name, host->host_name) == 0) {
        records |= (any || type == DNS_TYPE_A) ? MDNSMESSAGE_A : MDNSMESSAGE_HOST_NSEC;
    }
    return records;
}

/*
 * Reads the known answer record at *offset and moves *offset past it. Sets
 * *known to the deck's record it repeats, if it has at least half the TTL left
 * (RFC 6762 section 7.1), or 0.
 */
static bool read_known_answer(const mdnsmessage_host_t *host, const uint8_t *message,
                              size_t message_len, size_t *offset, uint32_t *known)
{
    char name[DNS_MAX_NAME_LEN + 1U];
    char target[DNS_MAX_NAME_LEN + 1U];

    *known = 0U;
    if (!read_name(message, message_len, offset, name, sizeof(name)) ||
        message_len - *offset < DNS_RECORD_FIELDS_SIZE) {
        return false;
    }
    const uint16_t type = read_u16(&message[*offset]);
    const uint32_t ttl = read_u32(&message[*offset + 4U]);
    const uint16_t data_len = read_u16(&message[*offset + 8U]);
    size_t data = *offset + DNS_RECORD_FIELDS_SIZE;
    if (data_len > message_len - data) {
        return false;
    }
    *offset = data + data_len;

    uint32_t record = 0U;
    switch (type) {
        case DNS_TYPE_PTR: {
            if (!read_name(message, message_len, &data, target, sizeof(target))) {
                break;
            }
            if (strcmp(name, MDNSMESSAGE_SERVICES_NAME) == 0 &&
                strcmp(target, MDNSMESSAGE_SERVICE_NAME) == 0) {
                record = MDNSMESSAGE_SERVICES_PTR;
            } else if (strcmp(name, MDNSMESSAGE_SERVICE_NAME) == 0 &&
                       strcmp(target, host->instance_name) == 0) {
                record = MDNSMESSAGE_SERVICE_PTR;
            }
        } break;
        case DNS_TYPE_SRV: {
            if (strcmp(name, host->instance_name) != 0 || data_len <= DNS_SRV_FIELDS_SIZE ||
                read_u16(&message[data]) != 0U || read_u16(&message[data + 2U]) != 0U ||
                read_u16(&message[data + 4U]) != host->service_port) {
                break;
            }
            data += DNS_SRV_FIELDS_SIZE;
            if (read_name(message, message_len, &data, target, sizeof(target)) &&
                strcmp(target, host->host_name) == 0) {
                record = MDNSMESSAGE_SRV;
            }
        } break;
        case DNS_TYPE_TXT: {
            if (strcmp(name, host->instance_name) == 0 && data_len == 1U && message[data] == 0U) {
                record = MDNSMESSAGE_TXT;
            }
        } break;
        case DNS_TYPE_A: {
            if (strcmp(name, host->host_name) == 0 && data_len == sizeof(host->address) &&
                memcmp(&message[data], host->address, sizeof(host->address)) == 0) {
                record = MDNSMESSAGE_A;
            }
        } break;
        default: {
        } break;
    }

    if (record != 0U && ttl >= record_ttl((mdnsmessage_record_t)record) / 2U) {
        *known = record;
    }
    return true;
}

void mdnsmessage_host_init(mdnsmessage_host_t *host, const char *label, uint16_t service_port)
{
    char lower[MDNSMESSAGE_LABEL_MAX_LEN + 1U];
    size_t len = 0U;

    while (len < MDNSMESSAGE_LABEL_MAX_LEN && label[len] != '\0') {
        lower[len] = (char)tolower((unsigned char)label[len]);
        len++;
    }
    lower[len] = '\0';
    snprintf(host->host_name, sizeof(host->host_name), "%s." MDNSMESSAGE_DOMAIN, lower);
    snprintf(host->instance_name, sizeof(host->instance_name), "%s." MDNSMESSAGE_SERVICE_NAME,
             lower);
    memset(host->address, 0, sizeof(host->address));
    host->service_port = service_port;
}

bool mdnsmessage_read_query(const mdnsmessage_host_t *host, const uint8_t *message,
                            size_t message_len, mdnsmessage_query_t *query)
{
    char name[DNS_MAX_NAME_LEN + 1U];

    if (message_len < DNS_HEADER_SIZE) {
        return false;
    }
    /* Only standard queries, and RFC 6762 section 18.11 drops any with an error code */
    const uint16_t flags = read_u16(&message[2]);
    if ((flags & (DNS_FLAG_RESPONSE | DNS_OPCODE_MASK | DNS_RCODE_MASK)) != 0U) {
        return false;
    }

    const uint16_t question_count = read_u16(&message[4]);
    const uint16_t known_answer_count = read_u16(&message[6]);
    uint32_t answers = 0U;
    bool unicast = true;
    size_t offset = DNS_HEADER_SIZE;
    for (uint16_t i = 0U; i < question_count; i++) {
        if (!read_name(message, message_len, &offset, name, sizeof(name)) ||
            message_len - offset < DNS_QUESTION_FIELDS_SIZE) {
            return false;
        }
        const uint16_t type = read_u16(&message[offset]);
        const uint16_t question_class = read_u16(&message[offset + 2U]);
        const uint16_t dns_class = question_class & (uint16_t)~DNS_CLASS_FLAG;
        offset += DNS_QUESTION_FIELDS_SIZE;

        if (dns_class != DNS_CLASS_IN && dns_class != DNS_CLASS_ANY) {
            continue;
        }
        const uint32_t records = match_question(host, name, type);
        if (records != 0U) {
            answers |= records;
            unicast = unicast && (question_class & DNS_CLASS_FLAG) != 0U;
        }
    }
    if (answers == 0U) {
        return false;
    }
    const size_t questions_end = offset;

    /* What the asker will look up next (RFC 6763 section 12) */
    uint32_t additionals = 0U;
    if ((answers & MDNSMESSAGE_SERVICE_PTR) != 0U) {
        additionals |= MDNSMESSAGE_SRV | MDNSMESSAGE_TXT | MDNSMESSAGE_A;
    }
    if ((answers & MDNSMESSAGE_SRV) != 0U) {
        additionals |= MDNSMESSAGE_A;
    }
    /*
     * RFC 6762 section 6.2: the address goes with the NSEC record saying there
     * is no IPv6 one, and the other way round
     */
    if ((answers & MDNSMESSAGE_HOST_NSEC) != 0U) {
        additionals |= MDNSMESSAGE_A;
    }
    if (((answers | additionals) & MDNSMESSAGE_A) != 0U) {
        additionals |= MDNSMESSAGE_HOST_NSEC;
    }

    /* Leave out what the asker already knows. A truncated list just means answering more. */
    for (uint16_t i = 0U; i < known_answer_count; i++) {
        uint32_t known;
        if (!read_known_answer(host, message, message_len, &offset, &known)) {
            break;
        }
        answers &= ~known;
        additionals &= ~known;
    }
    if (answers == 0U) {
        return false;
    }

    query->answers = answers;
    query->additionals = additionals & ~answers;
    query->unicast = unicast;
    query->questions_end = questions_end;
    return true;
}

size_t mdnsmessage_write_response(const mdnsmessage_host_t *host, uint32_t answers,
                                  uint32_t additionals, const uint8_t *legacy_query,
                                  size_t legacy_questions_end, uint8_t *response,
                                  size_t response_size)
{
    const bool legacy = legacy_query != NULL;
    writer_t writer = {
        .data = response,
        .size = response_size,
        .len = 0U,
        .overflow = false,
    };

    put_u16(&writer, legacy ? read_u16(&legacy_query[0]) : 0U);
    put_u16(&writer, DNS_FLAG_RESPONSE | DNS_FLAG_AUTHORITATIVE);
    put_u16(&writer, legacy ? read_u16(&legacy_query[4]) : 0U);
    put_u16(&writer, count_records(answers));
    put_u16(&writer, 0U);
    put_u16(&writer, count_records(additionals));
    if (legacy) {
        /* At the same offset as in the query, so compressed names still point right */
        put_bytes(&writer, &legacy_query[DNS_HEADER_SIZE],
                  legacy_questions_end - DNS_HEADER_SIZE);
    }
    put_records(&writer, host, answers, legacy);
    put_records(&writer, host, additionals, legacy);

    return writer.overflow ? 0U : writer.len;
}

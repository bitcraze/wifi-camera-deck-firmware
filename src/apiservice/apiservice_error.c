/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#include "apiservice_error.h"
#include "apiservice.h"
#include "apiservice_value.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* Only the API Service task handles requests and calls the get and set functions,
 * so one detail is enough and needs no lock. One extra byte shows whether the
 * text was cut, and one more holds the NUL of vsnprintf(). */
static char s_detail[APISERVICE_ERROR_DETAIL_MAX_BYTES + 2u];
static size_t s_detail_len;
static bool s_in_request;

static bool is_utf8_continuation(uint8_t byte)
{
    return (byte & 0xc0u) == 0x80u;
}

size_t apiservice_utf8_prefix_len(const uint8_t *text, size_t len,
                                      size_t limit)
{
    size_t cut;

    if (len <= limit) {
        return len;
    }

    /* text[limit] is the first byte left out. If it continues a character,
     * leave out the whole character. */
    cut = limit;
    while (cut > 0u && is_utf8_continuation(text[cut])) {
        cut--;
    }
    return cut;
}

void apiservice_error_detail_begin(void)
{
    s_detail_len = 0u;
    s_in_request = true;
}

void apiservice_error_detail_end(void)
{
    s_detail_len = 0u;
    s_in_request = false;
}

size_t apiservice_error_detail_get(const uint8_t **detail)
{
    *detail = (const uint8_t *)s_detail;
    return s_detail_len;
}

void apiservice_error_detail(const char *fmt, ...)
{
    va_list args;
    size_t len;

    if (!s_in_request || fmt == NULL) {
        return;
    }

    va_start(args, fmt);
    (void)vsnprintf(s_detail, sizeof(s_detail), fmt, args);
    va_end(args);

    len = strlen(s_detail);
    s_detail_len = apiservice_utf8_prefix_len(
        (const uint8_t *)s_detail, len, APISERVICE_ERROR_DETAIL_MAX_BYTES);
    if (!apiservice_string_is_valid((const uint8_t *)s_detail, s_detail_len)) {
        s_detail_len = 0u;
    }
}

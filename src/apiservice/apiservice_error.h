/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

/* The detail text of the ERROR response to the request that the API Service task
 * is handling. A get, set or command function sets it with
 * apiservice_error_detail() in apiservice.h, which calls
 * apiservice_error_detail_vset(). The functions below are for apiservice.c
 * and the host tests only. */

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/* Longest detail that fits in an ERROR response: the message limit minus the
 * kind, request id, error code and detail length bytes. */
#define APISERVICE_ERROR_DETAIL_MAX_BYTES 81u

/**
 * @brief Start a request: clear the detail and accept a new one.
 */
void apiservice_error_detail_begin(void);

/**
 * @brief End a request: clear the detail and ignore new ones until the next
 * request begins.
 */
void apiservice_error_detail_end(void);

/**
 * @brief Set the detail of the current request, as described for
 * apiservice_error_detail() in apiservice.h. Does nothing outside a request.
 *
 * @param fmt  printf() format of the text.
 * @param args The arguments of the format.
 */
void apiservice_error_detail_vset(const char *fmt, va_list args)
    __attribute__((format(printf, 1, 0)));

/**
 * @brief Get the detail of the current request.
 *
 * @param detail Out: the UTF-8 detail bytes, not NUL-terminated.
 *
 * @return Length of the detail in bytes, 0 when there is none.
 */
size_t apiservice_error_detail_get(const uint8_t **detail);

/**
 * @brief Length of the longest prefix of text that has at most limit bytes
 * and does not end inside a UTF-8 character.
 *
 * @param text  The UTF-8 text.
 * @param len   Length of text in bytes.
 * @param limit Largest length to return.
 */
size_t apiservice_utf8_prefix_len(const uint8_t *text, size_t len,
                                      size_t limit);

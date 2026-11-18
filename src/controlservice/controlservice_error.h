#pragma once

/* The detail text of the ERROR response to the request that the control task
 * is handling. A get or set function sets it with controlservice_error_detail()
 * in controlservice.h. The functions below are for the request handler only. */

#include <stddef.h>
#include <stdint.h>

/* Longest detail that fits in an ERROR response: the message limit minus the
 * kind, request id, error code and detail length bytes. */
#define CONTROLSERVICE_ERROR_DETAIL_MAX_BYTES 60u

/**
 * @brief Start a request: clear the detail and accept a new one.
 */
void controlservice_error_detail_begin(void);

/**
 * @brief End a request: clear the detail and ignore new ones until the next
 * request begins.
 */
void controlservice_error_detail_end(void);

/**
 * @brief Get the detail of the current request.
 *
 * @param detail Out: the UTF-8 detail bytes, not NUL-terminated.
 *
 * @return Length of the detail in bytes, 0 when there is none.
 */
size_t controlservice_error_detail_get(const uint8_t **detail);

/**
 * @brief Length of the longest prefix of text that has at most limit bytes
 * and does not end inside a UTF-8 character.
 *
 * @param text  The UTF-8 text.
 * @param len   Length of text in bytes.
 * @param limit Largest length to return.
 */
size_t controlservice_utf8_prefix_len(const uint8_t *text, size_t len,
                                      size_t limit);

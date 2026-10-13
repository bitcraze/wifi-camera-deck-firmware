#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "controlservice_value.h"

#define CONTROLSERVICE_OP_GET 0x01u
#define CONTROLSERVICE_OP_SET 0x02u
#define CONTROLSERVICE_OP_CMD 0x03u

#define CONTROLSERVICE_OP_OK 0x80u
#define CONTROLSERVICE_OP_VALUE 0x81u
#define CONTROLSERVICE_OP_ERROR 0x82u

#define CONTROLSERVICE_ERROR_MALFORMED_MESSAGE 0x01u
#define CONTROLSERVICE_ERROR_UNKNOWN_OPERATION 0x02u
#define CONTROLSERVICE_ERROR_UNKNOWN_PATH 0x03u
#define CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE 0x04u
#define CONTROLSERVICE_ERROR_INVALID_VALUE 0x05u
#define CONTROLSERVICE_ERROR_OPERATION_NOT_SUPPORTED 0x06u
#define CONTROLSERVICE_ERROR_COMMAND_REJECTED 0x07u
#define CONTROLSERVICE_ERROR_BUSY 0x08u
#define CONTROLSERVICE_ERROR_INTERNAL_ERROR 0x09u

#define CONTROLSERVICE_CONTRACT_ID "bitcraze.control"
#define CONTROLSERVICE_CONTRACT_ID_LEN (sizeof(CONTROLSERVICE_CONTRACT_ID) - 1u)
#define CONTROLSERVICE_VERSION_MAJOR 0u
#define CONTROLSERVICE_VERSION_MINOR 0u
#define CONTROLSERVICE_RX_CREDIT 1u

/* Return 0 on success, otherwise a CONTROLSERVICE_ERROR_* code. */
typedef uint8_t (*controlservice_get_fn_t)(const void *ctx, controlservice_value_t *out);
typedef uint8_t (*controlservice_set_fn_t)(void *ctx, const controlservice_value_t *in);

#include "controlservice_helpers.h"

/* Registration macros. Use one of these at file scope to register a path. */

/* Get and set functions written for this entry. Pass NULL for a function
 * that the entry does not have. */
#define CONTROL_FN(path_, type_, get, set)                                     \
    CONTROL(path_, type_, get, set, NULL)

/* A plain variable. access is R, W or RW. */
#define CONTROL_VAR(path_, var_, access_)                                      \
    CONTROL(path_, CONTROLSERVICE_TYPE_OF(var_),                               \
               CONTROLSERVICE_GET_IF_##access_(CONTROLSERVICE_VAR_GET_FN_OF(var_)), \
               CONTROLSERVICE_SET_IF_##access_(CONTROLSERVICE_VAR_SET_FN_OF(var_)), \
               &(var_))

/* A variable with a range check on SET. The path is read-write. */
#define CONTROL_RANGE(path_, var_, min_, max_)                                 \
    CONTROL_RANGE_(path_, var_, min_, max_, __COUNTER__)

/* A variable for development, read-write, under the path debug.<var>. */
#define CONTROL_DEBUG(var_) CONTROL_VAR("debug." #var_, var_, RW)

/**
 * @brief Initialize the control service.
 *
 * Call this once before the first request is handled. Until then every
 * path is unknown.
 */
void controlservice_init(void);

/**
 * @brief Handle one request message and write the response message.
 *
 * Supported request types:
 * - GET: read the value of a path. The response is VALUE.
 * - SET: write a value to a path. The response is OK.
 *
 * Any other request type, including CMD, gets an ERROR response. So does a
 * GET or SET request that fails.
 *
 * @param request           Buffer holding the encoded request.
 * @param request_len       Length of request in bytes.
 * @param response          Out: buffer that receives the encoded response.
 * @param response_capacity Size of response in bytes.
 * @param response_len      Out: length of the response in bytes, 0 if no
 *                          response was written.
 *
 * @return true if a response was written, including an ERROR response.
 *         false if a pointer is NULL, the request is shorter than the
 *         message header, or the response does not fit in response.
 */
bool controlservice_handle_request_message(const uint8_t *request,
                                           size_t request_len,
                                           uint8_t *response,
                                           size_t response_capacity,
                                           size_t *response_len);

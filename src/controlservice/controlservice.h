#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CONTROLSERVICE_OP_GET 0x01u
#define CONTROLSERVICE_OP_SET 0x02u
#define CONTROLSERVICE_OP_CMD 0x03u

#define CONTROLSERVICE_OP_OK 0x80u
#define CONTROLSERVICE_OP_VALUE 0x81u
#define CONTROLSERVICE_OP_ERROR 0x82u

#define CONTROLSERVICE_ERROR_MALFORMED_MESSAGE 0x01u
#define CONTROLSERVICE_ERROR_UNKNOWN_OPERATION 0x02u
#define CONTROLSERVICE_ERROR_UNKNOWN_PATH 0x03u

#define CONTROLSERVICE_CONTRACT_ID "bitcraze.control"
#define CONTROLSERVICE_CONTRACT_ID_LEN (sizeof(CONTROLSERVICE_CONTRACT_ID) - 1u)
#define CONTROLSERVICE_VERSION_MAJOR 0u
#define CONTROLSERVICE_VERSION_MINOR 0u
#define CONTROLSERVICE_RX_CREDIT 1u

bool controlservice_handle_request_message(const uint8_t *request,
                                           uint16_t request_len,
                                           uint8_t *response,
                                           size_t response_capacity,
                                           uint16_t *response_len);

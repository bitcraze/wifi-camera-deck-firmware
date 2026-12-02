/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

/* The operation codes and error codes of the API Service protocol. The
 * source of truth is docs/protocol/common/apiservice.md. */

#define APISERVICE_OP_GET 0x01u
#define APISERVICE_OP_SET 0x02u
#define APISERVICE_OP_CMD 0x03u

#define APISERVICE_OP_OK 0x80u
#define APISERVICE_OP_VALUE 0x81u
#define APISERVICE_OP_ERROR 0x82u

#define APISERVICE_OP_NOTIFY 0xc0u

#define APISERVICE_ERROR_MALFORMED_MESSAGE 0x01u
#define APISERVICE_ERROR_UNKNOWN_OPERATION 0x02u
#define APISERVICE_ERROR_UNKNOWN_PATH 0x03u
#define APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE 0x04u
#define APISERVICE_ERROR_INVALID_VALUE 0x05u
#define APISERVICE_ERROR_OPERATION_NOT_SUPPORTED 0x06u
#define APISERVICE_ERROR_COMMAND_REJECTED 0x07u
#define APISERVICE_ERROR_BUSY 0x08u
#define APISERVICE_ERROR_INTERNAL_ERROR 0x09u
/* Produced by the Initiator for a link that may not make the request. The
 * deck never sends it. */
#define APISERVICE_ERROR_ACCESS_DENIED 0x0au

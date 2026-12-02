/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#include "apiservice.h"
#include "apiservice_meta.h"
#include "apiservice_registry.h"

#include <string.h>

uint8_t apiservice_get_meta_schema_module_count(const void *ctx,
                                                apiservice_value_t *out)
{
    (void)ctx;
    /* More than 255 contracts cannot be listed. No device comes close. */
    const size_t count = apiservice_contract_entry_count();
    out->u8 = count > UINT8_MAX ? UINT8_MAX : (uint8_t)count;
    return 0;
}

uint8_t apiservice_cmd_meta_schema_module(const apiservice_value_t *arg,
                                          apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns.
     * APISERVICE_CONTRACT checks that an entry fits. */
    static uint8_t s_entry[APISERVICE_MAX_MESSAGE_BYTES];
    const apiservice_contract_entry_t *contract =
        apiservice_contract_entry_at(arg->u8);
    size_t len = 0u;

    if (contract == NULL) {
        apiservice_error_detail("index out of range");
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    if (contract->ns_len + contract->id_len + 5u > sizeof(s_entry)) {
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
    s_entry[len++] = (uint8_t)contract->ns_len;
    memcpy(&s_entry[len], contract->ns, contract->ns_len);
    len += contract->ns_len;
    s_entry[len++] = (uint8_t)contract->id_len;
    memcpy(&s_entry[len], contract->id, contract->id_len);
    len += contract->id_len;
    s_entry[len++] = contract->major;
    s_entry[len++] = contract->minor;
    s_entry[len++] = contract->flags;
    out->data = s_entry;
    out->len = len;
    return 0;
}

APISERVICE_STATE_FN("meta.schema_module_count", APISERVICE_VALUE_TYPE_U8,
                    apiservice_get_meta_schema_module_count, NULL);
APISERVICE_CMD("meta.schema_module", APISERVICE_VALUE_TYPE_U8,
               APISERVICE_VALUE_TYPE_BYTES, apiservice_cmd_meta_schema_module);

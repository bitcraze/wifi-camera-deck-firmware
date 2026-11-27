/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#include "apiservice.h"
#include "apiservice_meta.h"

/* schema_module_table with count = 0: no Schema Modules are implemented. */
static const uint8_t s_empty_schema_module_table[] = { 0u };

uint8_t apiservice_get_meta_schema_modules(const void *ctx,
                                               apiservice_value_t *out)
{
    (void)ctx;
    out->len = sizeof(s_empty_schema_module_table);
    out->data = s_empty_schema_module_table;
    return 0;
}

APISERVICE_STATE_FN("meta.schema_modules", APISERVICE_VALUE_TYPE_BYTES,
                    apiservice_get_meta_schema_modules, NULL);
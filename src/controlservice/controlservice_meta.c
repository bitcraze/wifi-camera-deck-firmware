#include "controlservice.h"
#include "controlservice_meta.h"

/* schema_module_table with count = 0: no Schema Modules are implemented. */
static const uint8_t s_empty_schema_module_table[] = { 0u };

uint8_t controlservice_get_meta_schema_modules(const void *ctx,
                                               controlservice_value_t *out)
{
    (void)ctx;
    out->len = sizeof(s_empty_schema_module_table);
    out->data = s_empty_schema_module_table;
    return 0;
}

CONTROL_FN("meta.schema_modules", CONTROLSERVICE_VALUE_TYPE_BYTES,
           controlservice_get_meta_schema_modules, NULL);

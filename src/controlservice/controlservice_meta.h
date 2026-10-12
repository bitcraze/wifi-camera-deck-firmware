#pragma once

#include <stdint.h>

#include "controlservice_value.h"

/* Get function of meta.schema_modules. It is declared here, and not static
 * in controlservice_meta.c, so that the host tests can use it by name. */
uint8_t controlservice_get_meta_schema_modules(const void *ctx,
                                               controlservice_value_t *out);

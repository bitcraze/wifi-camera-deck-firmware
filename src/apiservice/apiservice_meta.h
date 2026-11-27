/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

#include <stdint.h>

#include "apiservice_value.h"

/* Get function of meta.schema_modules. It is declared here, and not static
 * in apiservice_meta.c, so that the host tests can use it by name. */
uint8_t apiservice_get_meta_schema_modules(const void *ctx,
                                               apiservice_value_t *out);

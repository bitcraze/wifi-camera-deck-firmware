/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

#include <stdint.h>

#include "apiservice_value.h"

/* Get function of meta.schema_module_count and command function of
 * meta.schema_module, which list the contract entry table. They are declared
 * here, and not static in apiservice_meta.c, so that the host tests can use
 * them by name. */
uint8_t apiservice_get_meta_schema_module_count(const void *ctx,
                                                apiservice_value_t *out);
uint8_t apiservice_cmd_meta_schema_module(const apiservice_value_t *arg,
                                          apiservice_value_t *out);

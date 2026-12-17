/* The design in docs/protocol/apiservice-design.md decides the implementation
 * of this file. Make sure code and document are in sync. */

#pragma once

#include <stdint.h>

#include "apiservice_value.h"

/* Get function of meta.contract_count and command function of meta.contract,
 * which list the contract entry table. They are declared here, and not static
 * in apiservice_meta.c, so that the host tests can use them by name. */
uint8_t apiservice_get_meta_contract_count(const void *ctx,
                                           apiservice_value_t *out);
uint8_t apiservice_cmd_meta_contract(const apiservice_value_t *arg,
                                     apiservice_value_t *out);

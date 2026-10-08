#pragma once

#include <stddef.h>
#include <stdint.h>

#include "controlservice.h"

/* Functions shared by the units of the Control Service and its host tests. */

void controlservice_init_registry(const controlservice_entry_t *table,
                                  size_t count);
const controlservice_entry_t *controlservice_find_entry(const uint8_t *path,
                                                        uint8_t path_len);

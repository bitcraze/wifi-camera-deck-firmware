#include "controlservice.h"
#include "controlservice_internal.h"

/* The only file that references the entry table of the linker script. It is
 * left out of the host tests, which have no such table. */

/* Symbols of the linker script, at the start and the end of the entry table.
 * They are an accepted exception to the coding rule that global variables
 * may not be defined: the linker script defines them, and this file only
 * declares them. */
extern const controlservice_entry_t g_controlservice_start[];
extern const controlservice_entry_t g_controlservice_end[];

void controlservice_init(void)
{
    controlservice_init_registry(
        g_controlservice_start,
        (size_t)(g_controlservice_end - g_controlservice_start));
}

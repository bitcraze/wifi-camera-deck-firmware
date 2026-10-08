#include "controlservice.h"
#include "controlservice_internal.h"

/* The only file that references the entry table of the linker script. It is
 * left out of the host tests, which have no such table. */
extern const controlservice_entry_t __controlservice_start[];
extern const controlservice_entry_t __controlservice_end[];

void controlservice_init(void)
{
    controlservice_init_registry(
        __controlservice_start,
        (size_t)(__controlservice_end - __controlservice_start));
}

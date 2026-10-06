/* Adds the Control Service entry table to the default linker script of the
 * host, for test_control_service_macros.c. An entry is 40 bytes on a 64-bit
 * host, so the table is aligned to 8 and has no size ASSERT. */
SECTIONS
{
    .controlservice : {
        . = ALIGN(8);
        __controlservice_start = .;
        KEEP(*(SORT_BY_NAME(.controlservice.*)))
        __controlservice_end = .;
    }
}
INSERT AFTER .rodata;

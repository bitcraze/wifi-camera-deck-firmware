/* Adds the Control Service entry table to the default linker script of the
 * host, for every host test that links controlservice.c. Only
 * test_control_service_macros.c uses the table. An entry is 40 bytes on a
 * 64-bit host, so the table is aligned to 8 and has no size ASSERT. */
SECTIONS
{
    .controlservice : {
        . = ALIGN(8);
        g_controlservice_start = .;
        KEEP(*(SORT_BY_NAME(.controlservice.*)))
        g_controlservice_end = .;
    }
}
INSERT AFTER .rodata;

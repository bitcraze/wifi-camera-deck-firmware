/* Adds the API Service entry table to the default linker script of the
 * host, for every host test that links apiservice.c. Only
 * test_apiservice_macros.c uses the table. An entry is 40 bytes on a
 * 64-bit host, so the table is aligned to 8 and has no size ASSERT. */
SECTIONS
{
    .apiservice : {
        . = ALIGN(8);
        g_apiservice_start = .;
        KEEP(*(SORT_BY_NAME(.apiservice.*)))
        g_apiservice_end = .;
    }
}
INSERT AFTER .rodata;

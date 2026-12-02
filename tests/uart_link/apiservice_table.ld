/* Adds the API Service entry tables to the default linker script of the
 * host, for every host test that links apiservice.c. Only
 * test_apiservice_macros.c uses the tables. A state entry is 48 bytes, a
 * command entry 32 bytes and a contract entry 40 bytes on a 64-bit host, so
 * the tables are aligned to 8 and have no size ASSERT. */
SECTIONS
{
    .apiservice : {
        . = ALIGN(8);
        g_apiservice_state_start = .;
        KEEP(*(SORT_BY_NAME(.apiservice_state.*)))
        g_apiservice_state_end = .;
        . = ALIGN(8);
        g_apiservice_cmd_start = .;
        KEEP(*(SORT_BY_NAME(.apiservice_cmd.*)))
        g_apiservice_cmd_end = .;
        . = ALIGN(8);
        g_apiservice_contract_start = .;
        KEEP(*(SORT_BY_NAME(.apiservice_contract.*)))
        g_apiservice_contract_end = .;
    }
}
INSERT AFTER .rodata;

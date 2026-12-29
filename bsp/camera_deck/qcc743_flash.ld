/*
 * Copyright (c) 2024 Qualcomm Technologies, Inc. All rights reserved.
 * Copyright (c) 2026 Bitcraze AB
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Derived from bsp/board/qcc74xdk/qcc743_flash.ld
 * in the QCC74x SDK (QCCSDK-QCC74x). License text:
 * LICENSES/BSD-3-Clause-Qualcomm.txt
 */

/* configure the CPU type */
OUTPUT_ARCH( "riscv" )

/* configure the entry point */
ENTRY(__start)

StackSize    = 0x1000; /*  4KB */
HeapMinSize  = 0x1000; /*  4KB */
psram_heap_min_size = 0x1000;
__EM_SIZE = DEFINED(btble_controller_init) ? 32K : 0K;
wifi_ram_max_size = DEFINED(wifi_main) ? (160K -  __EM_SIZE): 32K;

remain_wifi_ram = 160K - wifi_ram_max_size - __EM_SIZE;

__RFTLV_SIZE_OFFSET = 1K;
__RFTLV_SIZE_HOLE = 2K;
__RFTLV_HEAD1_H = (0x46524C42); /* */
__RFTLV_HEAD1_L = (0x41524150); /* PAPA */

VerOffset = 0xc00;

MEMORY
{
    fw_header_memory  (rx)  : ORIGIN = 0xA0000000 - 0x1000, LENGTH = 4K
    xip_memory  (rx)  : ORIGIN = 0xA0000000, LENGTH = 4M
    ram_psram  (wxa)   : ORIGIN = 0xA8000000, LENGTH = 4M
    ram_nocache (!rx) : ORIGIN = 0x22FC0400, LENGTH = 320K - 1K + remain_wifi_ram /* reserved 1k for security */
    ram_memory  (!rx) : ORIGIN = 0x62FC0400, LENGTH = 320K - 1K + remain_wifi_ram /* reserved 1k for security */
    ram_wifi  (wxa)   : ORIGIN = 0x23038000 - wifi_ram_max_size - __EM_SIZE, LENGTH = wifi_ram_max_size
}

SECTIONS
{

    BOOT2_PT_ADDR = 0x63027c00;

    .fw_header :
    {
        KEEP(*(.fw_header))
    } > fw_header_memory

    .init :
    {
        KEEP (*(SORT_NONE(.init)))
        KEEP (*(SORT_NONE(.vector)))

    } > xip_memory

    .rftlv.tool :
    {
        . = ORIGIN(xip_memory) + __RFTLV_SIZE_OFFSET;
        PROVIDE( _ld_symbol_rftlv_address = . );
        LONG(__RFTLV_HEAD1_H);
        LONG(__RFTLV_HEAD1_L);
        . = ORIGIN(xip_memory) + __RFTLV_SIZE_OFFSET + __RFTLV_SIZE_HOLE;
    } > xip_memory

    .ver : AT(ORIGIN(xip_memory) + VerOffset)
    {
        LONG(0x42464c42);
        LONG(0x46524556);
        KEEP (*(.qcc74xverinf))
        LONG(0x42464c42);
        LONG(0x46524556);
        KEEP (*(.verinfo))
    } > xip_memory

    /* Before .text, which would otherwise take the functions listed in
     * .itcm_region. */
    .nocache_ram_region  : AT (__nocache_ram_load_addr)
    {
        . = ALIGN(4);
        __nocache_ram_data_start__ = .;

        *(.nocache_ram)

        . = ALIGN(4);
        __nocache_ram_data_end__ = .;
    } > ram_nocache

    .nocache_noinit_ram_region (NOLOAD) :
    {
        . = ALIGN(4);
        __nocache_noinit_ram_data_start__ = .;

        *(.nocache_noinit_ram)
        *(.noncacheable)

        . = ALIGN(4);
        __nocache_noinit_ram_data_end__ = .;
    } > ram_nocache

    /* Skip the nocache region */ 
    .ram_skip_nocache_region (NOLOAD) :
    {
        . += (__nocache_noinit_ram_data_end__ - ORIGIN(ram_nocache));
    } > ram_memory

    __itcm_load_addr = __nocache_ram_load_addr + SIZEOF(.nocache_ram_region);

    .itcm_region : AT (__itcm_load_addr)
    {
        . = ALIGN(4);
        __tcm_code_start__ = .;

        *(.tcm_code.*)
        *(.tcm_const.*)
        *(.sclock_rlt_code.*)
        *(.sclock_rlt_const.*)

        /* The code that runs for each packet of the video stream. From flash
         * it is too slow to send every frame: it does not stay in the
         * instruction cache, so it is read again for each packet. */
        /* Video stream */
        *(.text.mjpegstreamer_task)
        *(.text.udp_registration_poll_latest)

        /* lwIP */
        *(.text.do_memp_free_pool)
        *(.text.do_memp_malloc_pool)
        *(.text.etharp_output)
        *(.text.etharp_output_to_arp_index)
        *(.text.ethernet_output)
        *(.text.inet_chksum_pseudo)
        *(.text.ip4_addr_isbroadcast_u32)
        *(.text.ip4_output_if_src)
        *(.text.ip4_route)
        *(.text.ip_chksum_pseudo)
        *(.text.lwip_htons)
        *(.text.lwip_netconn_do_send)
        *(.text.lwip_standard_chksum)
        *(.text.mem_free)
        *(.text.mem_malloc)
        *(.text.memp_free)
        *(.text.memp_malloc)
        *(.text.net_al_tx_req)
        *(.text.net_buf_tx_all_shram)
        *(.text.net_buf_tx_free)
        *(.text.net_buf_tx_info)
        *(.text.net_if_output)
        *(.text.net_if_vif_info)
        *(.text.net_ip_chksum)
        *(.text.netbuf_alloc)
        *(.text.netbuf_delete)
        *(.text.netbuf_new)
        *(.text.netconn_apimsg)
        *(.text.netconn_err)
        *(.text.netconn_send)
        *(.text.netconn_sendto)
        *(.text.pbuf_add_header)
        *(.text.pbuf_add_header_impl)
        *(.text.pbuf_alloc)
        *(.text.pbuf_free)
        *(.text.pbuf_header)
        *(.text.pbuf_ref)
        *(.text.sys_arch_protect)
        *(.text.sys_arch_sem_wait)
        *(.text.sys_mutex_lock)
        *(.text.sys_mutex_unlock)
        *(.text.tcpip_send_msg_wait_sem)
        *(.text.udp_sendto)
        *(.text.udp_sendto_if)
        *(.text.udp_sendto_if_src)

        /* FreeRTOS */
        *(.text.prvAddCurrentTaskToDelayedList)
        *(.text.prvIsQueueEmpty)
        *(.text.prvUnlockQueue)
        *(.text.rtos_mutex_lock)
        *(.text.rtos_mutex_unlock)
        *(.text.rtos_queue_is_empty)
        *(.text.rtos_queue_read)
        *(.text.rtos_queue_write)
        *(.text.rtos_task_notify)
        *(.text.rtos_task_wait_notification)
        *(.text.ulTaskGenericNotifyTake)
        *(.text.uxQueueMessagesWaiting)
        *(.text.vListInsert)
        *(.text.vTaskEnterCritical)
        *(.text.vTaskExitCritical)
        *(.text.vTaskPlaceOnEventList)
        *(.text.xQueueGenericSend)
        *(.text.xQueueReceive)
        *(.text.xQueueSemaphoreTake)
        *(.text.xTaskCheckForTimeOut)
        *(.text.xTaskGenericNotify)
        *(.text.xTaskGetSchedulerState)
        *(.text.xTaskGetTickCount)
        *(.text.xTaskResumeAll)

        /* WiFi libraries */
        *(.text.bam_baw_index_compute_opt)
        *(.text.bam_check_ba_agg)
        *(.text.bam_set_baw_state)
        *(.text.bam_tx_cfm)
        *(.text.chan_is_on_channel)
        *(.text.chan_is_tx_allowed)
        *(.text.co_list_pop_front)
        *(.text.co_list_push_back)
        *(.text.coex_coord_on_wifi_suspend_enter)
        *(.text.coex_coord_on_wifi_wake)
        *(.text.fhost_tx_add_txq_to_sched.isra.0)
        *(.text.fhost_tx_cfm_push)
        *(.text.fhost_tx_del_txq_from_sched)
        *(.text.fhost_tx_get_hw_desc_pointers)
        *(.text.fhost_tx_get_staid)
        *(.text.fhost_tx_get_txq)
        *(.text.fhost_tx_release_buf)
        *(.text.fhost_tx_req)
        *(.text.fhost_tx_req_do)
        *(.text.fhost_tx_schedule)
        *(.text.fhost_tx_start)
        *(.text.ke_evt_clear)
        *(.text.ke_evt_schedule)
        *(.text.ke_evt_set)
        *(.text.ke_state_get)
        *(.text.mac_vif_get_index)
        *(.text.mac_vif_get_type)
        *(.text.macif_rx_buf_check)
        *(.text.macif_tx_data_ind)
        *(.text.macif_tx_evt)
        *(.text.me_update_buffer_control)
        *(.text.mm_timer_hw_set)
        *(.text.mm_timer_schedule)
        *(.text.mm_timer_set)
        *(.text.ps_check_tx_trigger_sent)
        *(.text.rc_calc_prob_ewma)
        *(.text.rc_calc_tp)
        *(.text.rc_cfm_singleton)
        *(.text.rc_check)
        *(.text.rc_check_valid_rate)
        *(.text.rc_get_duration)
        *(.text.rc_new_random_rate)
        *(.text.rc_set_aggregation_flag)
        *(.text.rc_update_counters)
        *(.text.rc_update_retry_chain)
        *(.text.rc_update_stats)
        *(.text.rtos_wifi_task_resume)
        *(.text.rtos_wifi_task_suspend)
        *(.text.tpc_get_vif_tx_power_vs_rate)
        *(.text.tpc_get_vif_tx_prot_power_vs_rate)
        *(.text.trpc_get_default_power_idx)
        *(.text.tx_desc_init_for_fhost)
        *(.text.tx_txdesc_get)
        *(.text.tx_txdesc_release)
        *(.text.txl_agg_check)
        *(.text.txl_cfm_evt)
        *(.text.txl_cntrl_push)
        *(.text.txl_he_bsr_compute)
        *(.text.txu_cntrl_cfm)
        *(.text.txu_cntrl_frame_build)
        *(.text.txu_cntrl_push)
        *(.text.txu_cntrl_sec_hdr_append)
        *(.text.txu_cntrl_sechdr_len_compute)
        *(.text.wifi_task)
        *(.text.wl_wlan_power_cfg_get)

        *qcc743_glb*.o*(.rodata*)
        *qcc743_pds*.o*(.rodata*)
        *qcc743_common*.o*(.rodata*)
        *qcc743_sf_cfg*.o*(.rodata*)
        *qcc743_sf_ctrl*.o*(.rodata*)
        *qcc743_sflash*.o*(.rodata*)
        *qcc743_xip_sflash*.o*(.rodata*)
        *qcc743_ef_ctrl*.o*(.rodata*)
        *qcc743_romapi_patch*.o*(.rodata*)

        . = ALIGN(4);
        __tcm_code_end__ = .;
    } > ram_memory

    .text :
    {
        . = ALIGN(4);
        __text_code_start__ = .;

        *(.text)
        *(.text.*)

        /* section information for shell */
        . = ALIGN(4);
        __fsymtab_start = .;
        KEEP(*(FSymTab))
        __fsymtab_end = .;

        /* section information for components's version */
        . = ALIGN(4);
        _version_info_section_start = .;
        KEEP(*(.version.*))
        _version_info_section_end = .;

        . = ALIGN(4);
        __vsymtab_start = .;
        KEEP(*(VSymTab))
        __vsymtab_end = .;

        /* section information for usb usbh_class_info */
        . = ALIGN(4);
        __usbh_class_info_start__ = .;
        KEEP(*(.usbh_class_info))
        . = ALIGN(4);
        __usbh_class_info_end__ = .;

        /*put .rodata**/
        *(EXCLUDE_FILE( *qcc743_glb*.o* \
                        *qcc743_pds*.o* \
                        *qcc743_common*.o* \
                        *qcc743_sf_cfg*.o* \
                        *qcc743_sf_ctrl*.o* \
                        *qcc743_sflash*.o* \
                        *qcc743_xip_sflash*.o* \
                        *qcc743_ef_ctrl*.o* \
                        *qcc743_romapi_patch*.o* ).rodata*)

        *(.srodata)
        *(.srodata.*)

        /* API Service state entry table */
        . = ALIGN(4);
        g_apiservice_state_start = .;
        KEEP(*(SORT_BY_NAME(.apiservice_state.*)))
        g_apiservice_state_end = .;

        /* API Service command entry table */
        . = ALIGN(4);
        g_apiservice_cmd_start = .;
        KEEP(*(SORT_BY_NAME(.apiservice_cmd.*)))
        g_apiservice_cmd_end = .;

        /* API Service contract entry table */
        . = ALIGN(4);
        g_apiservice_contract_start = .;
        KEEP(*(SORT_BY_NAME(.apiservice_contract.*)))
        g_apiservice_contract_end = .;

        /* global object for c++ */
        . = ALIGN(4);
        __preinit_array_start = .;
        KEEP (*(.preinit_array))
        __preinit_array_end = .;

        . = ALIGN(4);
        __init_array_start = .;
        KEEP (*(SORT_BY_INIT_PRIORITY(.init_array.*)))
        KEEP (*(.init_array))
        __init_array_end = .;

        /* _dump_sections for qcc74x_coredump.c*/
        . = ALIGN(4);
        PROVIDE( _dump_sections = ABSOLUTE(.));
        LONG(ORIGIN(ram_memory) + (__nocache_noinit_ram_data_end__ - ORIGIN(ram_nocache)));
        LONG(LENGTH(ram_memory) - (__nocache_noinit_ram_data_end__ - ORIGIN(ram_nocache)));
        LONG(ORIGIN(ram_nocache));
        LONG(__nocache_noinit_ram_data_end__ - ORIGIN(ram_nocache));
        LONG(ORIGIN(ram_wifi));
        LONG(LENGTH(ram_wifi));
        /*
        LONG(ORIGIN(ram_psram));
        LONG(LENGTH(ram_psram));
         */
        LONG(0x28010000); /* bt memory */
        LONG(__EM_SIZE);
        LONG(0xffffffff);
        LONG(0xffffffff);
        /* _dump_sections for qcc74x_coredump.c*/

        . = ALIGN(4);
        __text_code_end__ = .;
    } > xip_memory

    .build_id :
    {
        . = ALIGN(4);
        PROVIDE( elf_build_id = ABSOLUTE(.) + 16);
        *(.note.gnu.build-id)
    } > xip_memory

    . = ALIGN(4);
    __nocache_ram_load_addr = .;

    __dtcm_load_addr = __itcm_load_addr + SIZEOF(.itcm_region);

    .dtcm_region : AT (__dtcm_load_addr)
    {
        . = ALIGN(4);
        __tcm_data_start__ = .;

        *(.tcm_data)
        /* *finger_print.o(.data*) */

        . = ALIGN(4);
        __tcm_data_end__ = .;
    } > ram_memory

    __ram_load_addr = __dtcm_load_addr + SIZEOF(.dtcm_region);

    /* Data section */
    RAM_DATA : AT (__ram_load_addr)
    {
        . = ALIGN(4);
        __ram_data_start__ = .;

        PROVIDE( __global_pointer$ = . + 0x800 );

        *(.data)
        *(.data.*)
        *(.sdata)
        *(.sdata.*)
        *(.sdata2)
        *(.sdata2.*)

        . = ALIGN(8);
        *(._k_queue.static.*)
        *(._k_sem.static.*)
        *(._k_mutex.static.*)
        _bt_gatt_service_static_list_start = .;
        KEEP(*(SORT_BY_NAME("._bt_gatt_service_static.static.*")))
        _bt_gatt_service_static_list_end = .;
        _bt_l2cap_fixed_chan_list_start = .;
        KEEP(*(SORT_BY_NAME("._bt_l2cap_fixed_chan.static.*")))
        _bt_l2cap_fixed_chan_list_end = .;
        _bt_l2cap_br_fixed_chan_list_start = .;
        KEEP(*(SORT_BY_NAME("._bt_l2cap_br_fixed_chan.static.*")))
        _bt_l2cap_br_fixed_chan_list_end = .;

        . = ALIGN(4);
        __qcc74xlog_tags_start__ = .;
        *(.qcc74xlog_tags_array)
        . = ALIGN(4);
        __qcc74xlog_tags_end__ = .;
        __ram_data_end__ = .;
    } > ram_memory

    __psram_load_addr = (__ram_load_addr + SIZEOF (RAM_DATA));

    .psram_data_region : AT (__psram_load_addr)
    {
        . = ALIGN(4);
        __psram_data_start__ = .;

        KEEP(*(.psram_data*))

        . = ALIGN(4);
        __psram_data_end__ = .;
    } > ram_psram

    __etext_final = (__psram_load_addr + SIZEOF (.psram_data_region));
    ASSERT(__etext_final <= ORIGIN(xip_memory) + LENGTH(xip_memory), "code memory overflow")
    /* 24 is sizeof(apiservice_state_entry_t), 16 is
     * sizeof(apiservice_cmd_entry_t) and 20 is
     * sizeof(apiservice_contract_entry_t), checked by _Static_asserts in
     * src/apiservice/apiservice_registry.c */
    ASSERT((g_apiservice_state_end - g_apiservice_state_start) % 24 == 0,
           "apiservice state entry table is not a multiple of the entry size")
    ASSERT((g_apiservice_cmd_end - g_apiservice_cmd_start) % 16 == 0,
           "apiservice command entry table is not a multiple of the entry size")
    ASSERT((g_apiservice_contract_end - g_apiservice_contract_start) % 20 == 0,
           "apiservice contract entry table is not a multiple of the entry size")

    .stack (NOLOAD):
    {
        __StackLimit = .;
        . = ALIGN(16);
        . = . + StackSize;
        __StackTop = .;
        __freertos_irq_stack_top = .;
    } > ram_memory

    PROVIDE( __freertos_irq_stack_top = __StackTop);
    PROVIDE( _sp_main = __StackTop);
    PROVIDE( _sp_base = __StackLimit);

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        __bss_start__ = .;

        *(.bss*)
        *(.sbss*)
        *(COMMON)

        . = ALIGN(4);
        __bss_end__ = .;
    } > ram_memory

    .noinit_data (NOLOAD) :
    {
        . = ALIGN(4);
        __noinit_data_start__ = .;

        *(.noinit_data*)

        . = ALIGN(4);
        __noinit_data_end__ = .;
    } > ram_memory

    .heap (NOLOAD):
    {
        . = ALIGN(4);
        __HeapBase = .;

        KEEP(*(.heap*))

        . = ALIGN(4);
        __HeapLimit = .;
    } > ram_memory

    __HeapLimit = ORIGIN(ram_memory) + LENGTH(ram_memory);
    ASSERT(__HeapLimit - __HeapBase >= HeapMinSize, "heap region overflow")

    .psram_noinit_data (NOLOAD):
    {
        . = ALIGN(4);
        __psram_noinit_data_start__ = .;

        KEEP(*(.psram_noinit*))
        KEEP(*(.img_buf*))

        . = ALIGN(4);
        __psram_noinit_data_end__ = .;
    } > ram_psram

    .psram_heap (NOLOAD):
    {
        . = ALIGN(4);
        __psram_heap_base = .;
        KEEP(*(.psram_heap*))
        . = ALIGN(4);
        __psram_heap_end = .;
    } > ram_psram

    __psram_limit = ORIGIN(ram_psram) + LENGTH(ram_psram);
    ASSERT(__psram_limit - __psram_heap_base >= psram_heap_min_size, "psram heap region overflow")
 
    .wifibss (NOLOAD) :
    {
      PROVIDE( __wifi_bss_start = ADDR(.wifibss) );
      PROVIDE( __wifi_bss_end = ADDR(.wifibss) + SIZEOF(.wifibss) );
      _sshram = . ;
      *(SHAREDRAMIPC)
      *(SHAREDRAM)
      _eshram = . ;
      *ipc_shared.o(COMMON)
      *sdu_shared.o(COMMON)
      *hal_desc.o(COMMON)
      *txl_buffer_shared.o(COMMON)
      *txl_frame_shared.o(COMMON)
      *scan_shared.o(COMMON)
      *scanu_shared.o(COMMON)
      *mfp_bip.o(COMMON)
      *me_mic.o(COMMON)
      *(.wifi_ram*)
      . = ALIGN(16);
    } > ram_wifi

    PROVIDE( _heap_wifi_start = . );
    PROVIDE( _heap_wifi_size = ORIGIN(ram_wifi) + LENGTH(ram_wifi) - _heap_wifi_start );
    PROVIDE(__LD_CONFIG_EM_SEL = __EM_SIZE);
    ASSERT((wifi_ram_max_size + __EM_SIZE) <= 160K,"wifi ram overflow")
}


/*
 * Copyright (c) 2024 Qualcomm Technologies, Inc. All rights reserved.
 * Copyright (c) 2026 Bitcraze AB
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Derived from bsp/board/qcc74xdk/board.h
 * in the QCC74x SDK (QCCSDK-QCC74x). License text:
 * LICENSES/BSD-3-Clause-Qualcomm.txt
 */

#ifndef _BOARD_H
#define _BOARD_H

#include "board_control_uart.h"
#include "board_pins.h"

void board_init(void);
/* Connector UART selected by UART_SEL at boot for the Crazyflie control link. */
const board_control_uart_t *board_control_uart(void);
void board_control_uart_gpio_init(void);
void board_i2c0_gpio_init();
void board_spi0_gpio_init();
void board_pwm_gpio_init();
void board_adc_gpio_init();
void board_dac_gpio_init();
void board_emac_gpio_init();
void board_sdh_gpio_init();
void board_ir_gpio_init();
void board_dvp_gpio_init();
void board_i2s_gpio_init();
void board_timer_gpio_init();
void board_acomp_init();

int board_device_info_version();

#define DEFAULT_ACOMP_VREF_1V65 33

#ifdef LP_APP
void board_recovery(void);
void cmd_io_test(char *buf, int len, int argc, char **argv);
void cmd_acomp_test(char *buf, int len, int argc, char **argv);
#endif
#endif

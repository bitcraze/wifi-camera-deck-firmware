#ifndef _BOARD_H
#define _BOARD_H

#include "board_pins.h"

void board_init(void);
void board_connector_uart1_gpio_init(void);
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

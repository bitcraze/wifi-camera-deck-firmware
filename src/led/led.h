#ifndef LED_H
#define LED_H

#include <stdbool.h>

#include "qcc74x_gpio.h"

#define LED_AP  (GPIO_PIN_3)
#define LED_SYS (GPIO_PIN_14)
#define LED_SRV (GPIO_PIN_15)

void led_init(void);
void led_start(void);
void led_set_ap(bool on);
void led_set_sys(bool on);
void led_set_srv(bool on);
void led_set_ap_blink(bool enable);
void led_set_sys_blink(bool enable);
void led_set_srv_blink(bool enable);

#endif /* LED_H */
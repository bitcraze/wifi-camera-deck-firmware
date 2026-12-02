#ifndef LED_H
#define LED_H

#include <stdbool.h>
#include <stdint.h>

/* The LED module manages the LEDs of the deck. It reads the states it shows
 * from the other modules and decides the LED states itself; other modules
 * do not control the LEDs. See docs/leds.md. */

/* Sets up the LED pins and creates the LED task. 0 on success. */
int32_t led_init(void);

/* Whether all modules initialized successfully. Called once by main(),
 * before the scheduler starts. On failure the LEDs show the system init
 * failure pattern until restart. */
void led_set_system_init_result(bool success);

#endif /* LED_H */

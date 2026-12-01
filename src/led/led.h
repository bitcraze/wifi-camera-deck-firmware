#ifndef LED_H
#define LED_H

/* The LED module manages the LEDs of the deck. It reads the states it shows
 * from the other modules and decides the LED states itself; other modules
 * do not control the LEDs. */

void led_init(void);
void led_start(void);

#endif /* LED_H */

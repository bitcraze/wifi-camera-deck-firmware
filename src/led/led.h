#ifndef LED_H
#define LED_H

#include <stdint.h>

typedef enum {
    LED_AP,    /* GREEN */
    LED_SYS,   /* BLUE */
    LED_SRV,   /* RED */
    LED_COUNT,
} led_id_t;

void led_init(void);
void led_start(void);
void led_set_on(led_id_t id);
void led_set_off(led_id_t id);
void led_set_blink(led_id_t id, uint32_t period_ms); /* period_ms is clamped to [100 ms, 10 s] */

#endif /* LED_H */

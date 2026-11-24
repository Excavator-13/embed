#ifndef ICAR_BSP_LED_H
#define ICAR_BSP_LED_H

/* 实验指导指定：PC1，高电平点亮板载 LED。 */
void bsp_led_init(void);
void bsp_led_on(void);
void bsp_led_off(void);

#endif

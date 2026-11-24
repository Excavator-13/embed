#include "bsp_led.h"

#include "at32f403a_407.h"
#include "at32f403a_407_gpio.h"

#define LED_CLK CRM_GPIOC_PERIPH_CLOCK
#define LED_PIN GPIO_PINS_1
#define LED_GPIO GPIOC

void bsp_led_init(void)
{
    gpio_init_type config;

    crm_periph_clock_enable(LED_CLK, TRUE);
    /* 先将输出锁存器置低，初始化后保持灭灯。 */
    gpio_bits_reset(LED_GPIO, LED_PIN);
    gpio_default_para_init(&config);
    config.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    config.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    config.gpio_mode = GPIO_MODE_OUTPUT;
    config.gpio_pins = LED_PIN;
    config.gpio_pull = GPIO_PULL_NONE;
    gpio_init(LED_GPIO, &config);
}

void bsp_led_on(void)
{
    gpio_bits_set(LED_GPIO, LED_PIN);
}

void bsp_led_off(void)
{
    gpio_bits_reset(LED_GPIO, LED_PIN);
}

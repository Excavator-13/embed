#include "encoder.h"

#include "at32f403a_407.h"

/* Unsigned cumulative counts wrap modulo 2^32 in either direction. */
static volatile uint32_t totals[MOTOR_COUNT];

void EXINT0_IRQHandler(void);
void EXINT2_IRQHandler(void);
void EXINT9_5_IRQHandler(void);
void EXINT15_10_IRQHandler(void);

static void count_edge(unsigned int wheel, gpio_type *port, uint16_t a, uint16_t b, uint32_t line)
{
    if (exint_flag_get(line) == RESET) {
        return;
    }
    exint_flag_clear(line);
    /* Read both encoder inputs in the same register access. A is sampled
       on both edges, giving two counts per electrical quadrature cycle. */
    uint16_t pins = gpio_input_data_read(port);
    bool equal = ((pins & a) != 0U) == ((pins & b) != 0U);
    if (equal) {
        ++totals[wheel];
    } else {
        --totals[wheel];
    }
}

/* The wheel order follows the schematic M1_C1/C2, M2_C1/C2, etc. */
void EXINT2_IRQHandler(void)
{
    count_edge(0, GPIOA, GPIO_PINS_2, GPIO_PINS_3, EXINT_LINE_2);
}

void EXINT0_IRQHandler(void)
{
    count_edge(1, GPIOB, GPIO_PINS_0, GPIO_PINS_1, EXINT_LINE_0);
}

void EXINT15_10_IRQHandler(void)
{
    count_edge(2, GPIOB, GPIO_PINS_14, GPIO_PINS_15, EXINT_LINE_14);
}

void EXINT9_5_IRQHandler(void)
{
    count_edge(3, GPIOB, GPIO_PINS_9, GPIO_PINS_8, EXINT_LINE_9);
}

void encoder_init(void)
{
    crm_periph_clock_enable(CRM_IOMUX_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_GPIOA_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_GPIOB_PERIPH_CLOCK, AT_TRUE);
    gpio_init_type pins;
    gpio_default_para_init(&pins);
    pins.gpio_mode = GPIO_MODE_INPUT;
    pins.gpio_pull = GPIO_PULL_NONE;
    pins.gpio_pins = GPIO_PINS_2 | GPIO_PINS_3;
    gpio_init(GPIOA, &pins);
    pins.gpio_pins = GPIO_PINS_0 | GPIO_PINS_1 | GPIO_PINS_8 | GPIO_PINS_9 | GPIO_PINS_14 | GPIO_PINS_15;
    gpio_init(GPIOB, &pins);

    gpio_exint_line_config(GPIO_PORT_SOURCE_GPIOA, GPIO_PINS_SOURCE2);
    gpio_exint_line_config(GPIO_PORT_SOURCE_GPIOB, GPIO_PINS_SOURCE0);
    gpio_exint_line_config(GPIO_PORT_SOURCE_GPIOB, GPIO_PINS_SOURCE14);
    gpio_exint_line_config(GPIO_PORT_SOURCE_GPIOB, GPIO_PINS_SOURCE9);

    exint_init_type interrupt;
    exint_default_para_init(&interrupt);
    interrupt.line_enable = AT_TRUE;
    interrupt.line_mode = EXINT_LINE_INTERRUPUT;
    interrupt.line_select = EXINT_LINE_0 | EXINT_LINE_2 | EXINT_LINE_9 | EXINT_LINE_14;
    interrupt.line_polarity = EXINT_TRIGGER_BOTH_EDGE;
    exint_init(&interrupt);
    exint_flag_clear(interrupt.line_select);
    NVIC_ClearPendingIRQ(EXINT0_IRQn);
    NVIC_ClearPendingIRQ(EXINT2_IRQn);
    NVIC_ClearPendingIRQ(EXINT9_5_IRQn);
    NVIC_ClearPendingIRQ(EXINT15_10_IRQn);
    nvic_irq_enable(EXINT0_IRQn, 2, 0);
    nvic_irq_enable(EXINT2_IRQn, 2, 0);
    nvic_irq_enable(EXINT9_5_IRQn, 2, 0);
    nvic_irq_enable(EXINT15_10_IRQn, 2, 0);
}

void encoder_snapshot(uint32_t counts[MOTOR_COUNT])
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    for (unsigned int i = 0; i < MOTOR_COUNT; ++i) {
        counts[i] = totals[i];
    }
    __set_PRIMASK(mask);
}

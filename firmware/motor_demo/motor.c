#include "motor.h"
#include "motor_logic.h"

#include "at32f403a_407.h"

typedef struct {
    tmr_type *timer;
    gpio_type *port;
    uint16_t pin_a, pin_b;
    tmr_channel_select_type channel_a, channel_b;
    bool channel_b_complementary;
} MotorPins;

/* Schematic M1A/B through M4A/B. M2B is TMR1_CH2C on PE10. */
static const MotorPins motors[MOTOR_COUNT] = {
    {TMR2, GPIOA, GPIO_PINS_0, GPIO_PINS_1, TMR_SELECT_CHANNEL_1, TMR_SELECT_CHANNEL_2, false},
    {TMR1, GPIOE, GPIO_PINS_9, GPIO_PINS_10, TMR_SELECT_CHANNEL_1, TMR_SELECT_CHANNEL_2, true},
    {TMR4, GPIOD, GPIO_PINS_15, GPIO_PINS_14, TMR_SELECT_CHANNEL_4, TMR_SELECT_CHANNEL_3, false},
    {TMR9, GPIOE, GPIO_PINS_5, GPIO_PINS_6, TMR_SELECT_CHANNEL_1, TMR_SELECT_CHANNEL_2, false},
};

static volatile MotorState state = MOTOR_STOP_COMMAND;
static bool initialized;
static uint32_t timeout_prescaler;
static uint32_t timeout_ms;

void TMR6_GLOBAL_IRQHandler(void);

static void pin_mode(gpio_type *port, uint16_t pins, gpio_mode_type mode)
{
    gpio_init_type config;
    gpio_default_para_init(&config);
    config.gpio_pins = pins;
    config.gpio_mode = mode;
    config.gpio_pull = GPIO_PULL_NONE;
    config.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    config.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    gpio_init(port, &config);
}

static void stop_outputs(void)
{
    /* Disconnect all timer outputs and drive the AM2857 inputs low (coast). */
    for (unsigned int i = 0; i < MOTOR_COUNT; ++i) {
        const MotorPins *motor = &motors[i];
        uint16_t pins = (uint16_t)(motor->pin_a | motor->pin_b);
        gpio_bits_reset(motor->port, pins);
        pin_mode(motor->port, pins, GPIO_MODE_OUTPUT);
        tmr_channel_value_set(motor->timer, motor->channel_a, 0);
        tmr_channel_value_set(motor->timer, motor->channel_b, 0);
    }
}

static uint32_t timer_clock(uint32_t apb_hz, uint32_t ahb_hz)
{
    return apb_hz == ahb_hz ? apb_hz : apb_hz * 2U;
}

static void pwm_channel(tmr_type *timer, tmr_channel_select_type channel, bool complementary)
{
    tmr_output_config_type config;
    tmr_output_default_para_init(&config);
    config.oc_mode = TMR_OUTPUT_CONTROL_PWM_MODE_A;
    config.oc_polarity = TMR_OUTPUT_ACTIVE_HIGH;
    config.oc_idle_state = AT_FALSE;
    config.oc_output_state = complementary ? AT_FALSE : AT_TRUE;
    /* Use active-high polarity for M2B (TMR1_CH2C) so its duty follows the command. */
    config.occ_polarity = TMR_OUTPUT_ACTIVE_HIGH;
    config.occ_idle_state = AT_FALSE;
    config.occ_output_state = complementary ? AT_TRUE : AT_FALSE;
    tmr_output_channel_config(timer, channel, &config);
    tmr_channel_value_set(timer, channel, 0);
}

bool motor_init(void)
{
    crm_periph_clock_enable(CRM_IOMUX_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_GPIOA_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_GPIOD_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_GPIOE_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_TMR1_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_TMR2_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_TMR4_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_TMR9_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_TMR6_PERIPH_CLOCK, AT_TRUE);

    stop_outputs();
    gpio_pin_remap_config(TMR1_MUX_11, AT_TRUE);
    gpio_pin_remap_config(TMR2_MUX_10, AT_TRUE);
    gpio_pin_remap_config(TMR4_MUX, AT_TRUE);
    gpio_pin_remap_config(TMR9_MUX, AT_TRUE);

    crm_clocks_freq_type clocks;
    crm_clocks_freq_get(&clocks);
    uint32_t apb1_timer_hz = timer_clock(clocks.apb1_freq, clocks.ahb_freq);
    uint32_t apb2_timer_hz = timer_clock(clocks.apb2_freq, clocks.ahb_freq);
    const uint32_t pwm_counter_hz = MOTOR_PWM_PERIOD * MOTOR_PWM_HZ;
    if (apb1_timer_hz == 0U || apb2_timer_hz == 0U ||
        apb1_timer_hz % pwm_counter_hz != 0U || apb2_timer_hz % pwm_counter_hz != 0U ||
        apb1_timer_hz % 10000U != 0U || apb1_timer_hz / 10000U > 65536U) {
        return false;
    }
    timeout_prescaler = apb1_timer_hz / 10000U - 1U;

    for (unsigned int i = 0; i < MOTOR_COUNT; ++i) {
        const MotorPins *motor = &motors[i];
        uint32_t hz = motor->timer == TMR1 || motor->timer == TMR9 ? apb2_timer_hz : apb1_timer_hz;
        tmr_reset(motor->timer);
        tmr_base_init(motor->timer, MOTOR_PWM_PERIOD - 1U, hz / pwm_counter_hz - 1U);
        tmr_cnt_dir_set(motor->timer, TMR_COUNT_UP);
        pwm_channel(motor->timer, motor->channel_a, false);
        pwm_channel(motor->timer, motor->channel_b, motor->channel_b_complementary);
        if (motor->timer == TMR1) {
            tmr_output_enable(TMR1, AT_TRUE);
        }
        tmr_counter_enable(motor->timer, AT_TRUE);
    }
    tmr_reset(TMR6);
    NVIC_ClearPendingIRQ(TMR6_GLOBAL_IRQn);
    nvic_irq_enable(TMR6_GLOBAL_IRQn, 1, 0);
    initialized = true;
    return true;
}

bool motor_run(uint8_t wheel, int16_t pwm, uint32_t duration_ms)
{
    if (wheel >= MOTOR_COUNT) {
        return false;
    }
    int16_t outputs[MOTOR_COUNT] = {0};
    outputs[wheel] = pwm;
    return motor_run_group(outputs, duration_ms);
}

bool motor_run_group(const int16_t pwm[MOTOR_COUNT], uint32_t duration_ms)
{
    if (!initialized || duration_ms == 0U || duration_ms > MOTOR_MAX_DURATION_MS) {
        return false;
    }
    uint32_t compare[MOTOR_COUNT];
    bool any = false;
    for (unsigned int i = 0; i < MOTOR_COUNT; ++i) {
        compare[i] = motor_duty_compare(pwm[i]);
        if (pwm[i] != 0 && compare[i] == 0U) {
            return false;
        }
        any = any || compare[i] != 0U;
    }
    if (!any) {
        return false;
    }
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    if (state == MOTOR_RUNNING) {
        __set_PRIMASK(mask);
        return false;
    }
    stop_outputs();
    /* TMR6 is a one-shot, independent of the sampling/serial thread. */
    tmr_counter_enable(TMR6, AT_FALSE);
    timeout_ms = duration_ms;
    tmr_base_init(TMR6, duration_ms * 10U - 1U, timeout_prescaler);
    tmr_counter_value_set(TMR6, 0U);
    tmr_one_cycle_mode_enable(TMR6, AT_TRUE);
    tmr_flag_clear(TMR6, TMR_OVF_FLAG);
    NVIC_ClearPendingIRQ(TMR6_GLOBAL_IRQn);
    tmr_interrupt_enable(TMR6, TMR_OVF_INT, AT_TRUE);
    state = MOTOR_RUNNING;
    tmr_counter_enable(TMR6, AT_TRUE);
    for (unsigned int i = 0; i < MOTOR_COUNT; ++i) {
        if (compare[i] == 0U) {
            continue;
        }
        const MotorPins *motor = &motors[i];
        bool forward = pwm[i] > 0;
        tmr_channel_value_set(motor->timer, forward ? motor->channel_a : motor->channel_b, compare[i]);
        pin_mode(motor->port, forward ? motor->pin_a : motor->pin_b, GPIO_MODE_MUX);
    }
    __set_PRIMASK(mask);
    return true;
}

/* Never re-enable outputs or clear a pending expiry when renewing a live pulse. */
bool motor_renew(uint32_t remaining_ms)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    bool live = state == MOTOR_RUNNING && remaining_ms > 0U && remaining_ms <= timeout_ms &&
                tmr_flag_get(TMR6, TMR_OVF_FLAG) == RESET;
    if (live) {
        tmr_counter_value_set(TMR6, (timeout_ms - remaining_ms) * 10U);
    }
    __set_PRIMASK(mask);
    return live;
}

MotorState motor_stop(MotorState reason)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    tmr_counter_enable(TMR6, AT_FALSE);
    tmr_interrupt_enable(TMR6, TMR_OVF_INT, AT_FALSE);
    tmr_flag_clear(TMR6, TMR_OVF_FLAG);
    NVIC_ClearPendingIRQ(TMR6_GLOBAL_IRQn);
    stop_outputs();
    if (state == MOTOR_RUNNING) {
        state = reason;
    }
    MotorState stopped = state;
    __set_PRIMASK(mask);
    return stopped;
}

MotorState motor_state(void)
{
    return state;
}

void TMR6_GLOBAL_IRQHandler(void)
{
    if (tmr_flag_get(TMR6, TMR_OVF_FLAG) != RESET) {
        (void)motor_stop(MOTOR_STOP_TMR6);
    }
}

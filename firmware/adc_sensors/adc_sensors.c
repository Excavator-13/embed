#include "adc_sensors.h"

#include <stdbool.h>

#include "at32f403a_407.h"

static uint32_t cycles_per_us;

static bool before_deadline(uint32_t start, uint32_t duration_us)
{
    return (uint32_t)(DWT->CYCCNT - start) < duration_us * cycles_per_us;
}

static bool convert_channel(uint16_t *value)
{
    adc_flag_clear(ADC2, ADC_CCE_FLAG);
    uint32_t start = DWT->CYCCNT;
    adc_ordinary_software_trigger_enable(ADC2, AT_TRUE);
    while (adc_flag_get(ADC2, ADC_CCE_FLAG) == RESET) {
        if (!before_deadline(start, 1000U)) {
            return false;
        }
    }
    *value = adc_ordinary_conversion_data_get(ADC2);
    return true;
}

static bool read_channel(adc_channel_select_type channel, uint16_t *value)
{
    /* Let high-impedance inputs settle after switching the ADC multiplexer. */
    adc_ordinary_channel_set(ADC2, channel, 1, ADC_SAMPLETIME_239_5);
    uint16_t discarded;
    return convert_channel(&discarded) && convert_channel(value);
}

static bool read_dust(uint16_t *value)
{
    adc_ordinary_channel_set(ADC2, ADC_CHANNEL_6, 1, ADC_SAMPLETIME_28_5);
    /* Discard the first conversion with the LED off to preserve pulse timing. */
    uint16_t discarded;
    if (!convert_channel(&discarded)) {
        return false;
    }
    adc_flag_clear(ADC2, ADC_CCE_FLAG);

    /* GP2Y1010AU0F: active-low LED pulse, sample at 280 us, off at 320 us.
       Keep interrupts enabled outside this short pulse. SysTick is owned by LiteOS. */
    uint32_t previous_mask = __get_PRIMASK();
    __disable_irq();
    gpio_bits_reset(GPIOC, GPIO_PINS_8);
    uint32_t start = DWT->CYCCNT;
    while (before_deadline(start, 280U)) {
    }
    adc_ordinary_software_trigger_enable(ADC2, AT_TRUE);
    while (adc_flag_get(ADC2, ADC_CCE_FLAG) == RESET && before_deadline(start, 310U)) {
    }
    bool ready = adc_flag_get(ADC2, ADC_CCE_FLAG) != RESET;
    if (ready) {
        *value = adc_ordinary_conversion_data_get(ADC2);
    }
    while (before_deadline(start, 320U)) {
    }
    gpio_bits_set(GPIOC, GPIO_PINS_8);
    __set_PRIMASK(previous_mask);
    return ready;
}

AdcSensorStatus adc_sensors_init(bool slow)
{
    /* Use the Cortex-M4 cycle counter without changing the kernel's SysTick. */
    cycles_per_us = system_core_clock / 1000000U;
    if (cycles_per_us == 0U || (DWT->CTRL & DWT_CTRL_NOCYCCNT_Msk) != 0U) {
        return ADC_SENSORS_DWT_UNAVAILABLE;
    }
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    uint32_t start = DWT->CYCCNT;
    __NOP();
    __NOP();
    if (DWT->CYCCNT == start) {
        return ADC_SENSORS_DWT_STOPPED;
    }

    crm_periph_clock_enable(CRM_GPIOA_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_GPIOC_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_ADC1_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_ADC2_PERIPH_CLOCK, AT_TRUE);

    gpio_init_type pin;
    gpio_default_para_init(&pin);
    pin.gpio_mode = GPIO_MODE_ANALOG;
    pin.gpio_pull = GPIO_PULL_NONE;
    pin.gpio_pins = GPIO_PINS_4 | GPIO_PINS_5 | GPIO_PINS_6 | GPIO_PINS_7;
    gpio_init(GPIOA, &pin);

    /* Preload the output latch high before enabling the dust LED output. */
    gpio_bits_set(GPIOC, GPIO_PINS_8);
    gpio_default_para_init(&pin);
    pin.gpio_pins = GPIO_PINS_8;
    pin.gpio_mode = GPIO_MODE_OUTPUT;
    pin.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    pin.gpio_pull = GPIO_PULL_UP;
    gpio_init(GPIOC, &pin);

    adc_reset(ADC2);
    crm_adc_clock_div_set(slow ? CRM_ADC_DIV_16 : CRM_ADC_DIV_6);
    adc_combine_mode_select(ADC_INDEPENDENT_MODE);
    adc_base_config_type config;
    adc_base_default_para_init(&config);
    config.data_align = ADC_RIGHT_ALIGNMENT;
    config.ordinary_channel_length = 1;
    config.sequence_mode = AT_FALSE;
    config.repeat_mode = AT_FALSE;
    adc_base_config(ADC2, &config);
    adc_ordinary_conversion_trigger_set(ADC2, ADC12_ORDINARY_TRIG_SOFTWARE, AT_TRUE);
    adc_enable(ADC2, AT_TRUE);

    start = DWT->CYCCNT;
    while (before_deadline(start, 10U)) {
    }
    adc_calibration_init(ADC2);
    start = DWT->CYCCNT;
    while (adc_calibration_init_status_get(ADC2) != RESET) {
        if (!before_deadline(start, 10000U)) {
            return ADC_SENSORS_CALIBRATION_INIT_TIMEOUT;
        }
    }
    adc_calibration_start(ADC2);
    start = DWT->CYCCNT;
    while (adc_calibration_status_get(ADC2) != RESET) {
        if (!before_deadline(start, 10000U)) {
            return ADC_SENSORS_CALIBRATION_TIMEOUT;
        }
    }
    return ADC_SENSORS_OK;
}

static bool read_light_series(uint16_t values[PA5_COUNT])
{
    /* r0 is the first conversion after switching. Do not discard or log here. */
    adc_ordinary_channel_set(ADC2, ADC_CHANNEL_5, 1, ADC_SAMPLETIME_239_5);
    for (unsigned int i = 0; i < PA5_COUNT; ++i) {
        if (!convert_channel(&values[i])) {
            return false;
        }
    }
    return true;
}

AdcSensorStatus adc_sensors_read(AdcSensorSample *sample)
{
    AdcSensorSample result;
    if (!read_channel(ADC_CHANNEL_4, &result.gas)) {
        return ADC_SENSORS_GAS_TIMEOUT;
    }
    if (!read_light_series(result.after_pa4)) {
        return ADC_SENSORS_LIGHT_TIMEOUT;
    }
    if (!read_dust(&result.dust)) {
        return ADC_SENSORS_DUST_TIMEOUT;
    }
    if (!read_light_series(result.after_pa6)) {
        return ADC_SENSORS_LIGHT_TIMEOUT;
    }
    if (!read_channel(ADC_CHANNEL_7, &result.pa7)) {
        return ADC_SENSORS_PA7_TIMEOUT;
    }
    *sample = result;
    return ADC_SENSORS_OK;
}

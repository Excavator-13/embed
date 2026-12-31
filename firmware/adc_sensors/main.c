#include <stdint.h>
#include <stdio.h>

#include "adc_sensors.h"
#include "cmsis_os2.h"
#include "ohos_init.h"

static unsigned long adc_percent(uint16_t raw)
{
    return (unsigned long)raw * 100UL / 4095UL;
}

static const char *const status_text[] = {
    [ADC_SENSORS_DWT_UNAVAILABLE] = "dwt_unavailable",
    [ADC_SENSORS_DWT_STOPPED] = "dwt_stopped",
    [ADC_SENSORS_CALIBRATION_INIT_TIMEOUT] = "calibration_init_timeout",
    [ADC_SENSORS_CALIBRATION_TIMEOUT] = "calibration_timeout",
    [ADC_SENSORS_LIGHT_TIMEOUT] = "light_timeout pin=PA5",
    [ADC_SENSORS_GAS_TIMEOUT] = "gas_timeout pin=PA4",
    [ADC_SENSORS_DUST_TIMEOUT] = "dust_timeout pin=PA6 led=PC8",
    [ADC_SENSORS_PA7_TIMEOUT] = "pa7_timeout pin=PA7",
};

static void print_series(unsigned long frame, unsigned int div, const char *pin,
                         uint16_t pre, const uint16_t values[PA5_COUNT])
{
    printf("frame=%lu div=%u pre=%s raw=%u PA5=[", frame, div, pin, (unsigned int)pre);
    for (unsigned int i = 0; i < PA5_COUNT; ++i) {
        printf("%s%u", i == 0U ? "" : ",", (unsigned int)values[i]);
    }
    printf("]\r\n");
}

static void sensor_task(void *argument)
{
    (void)argument;
    uint32_t period = (uint32_t)(((uint64_t)osKernelGetTickFreq() * 200U + 999U) / 1000U) + 1U;
    uint32_t retry_period = osKernelGetTickFreq() + 1U;
    unsigned long frame = 0;
    bool slow = false;
    for (;;) {
        /* Switch the shared ADC divider only with ADC2 reset, then recalibrate. */
        AdcSensorStatus status = adc_sensors_init(slow);
        if (status != ADC_SENSORS_OK) {
            printf("ADC2 init failed: %s\r\n", status_text[status]);
            (void)osDelay(retry_period);
            continue;
        }
        if (frame == 0UL) {
            printf("ADC2 PA5 settling div=6/16 pre=PA4/PA6 n=%u aux=PA7\r\n", PA5_COUNT);
        }
        AdcSensorSample sample;
        status = adc_sensors_read(&sample);
        if (status != ADC_SENSORS_OK) {
            printf("ADC2 conversion failed: %s\r\n", status_text[status]);
            (void)osDelay(retry_period);
            continue;
        }
        unsigned int div = slow ? 16U : 6U;
        ++frame;
        print_series(frame, div, "PA4", sample.gas, sample.after_pa4);
        print_series(frame, div, "PA6", sample.dust, sample.after_pa6);
        uint16_t light = sample.after_pa4[PA5_COUNT - 1U];
        unsigned long dust_estimate = sample.dust == 0U ? 0UL : 17UL * sample.dust - 10UL;
        printf("light_raw=%u light_adc_pct=%lu gas_raw=%u gas_adc_pct=%lu pa7_raw=%u\r\n",
               (unsigned int)light, adc_percent(light),
               (unsigned int)sample.gas, adc_percent(sample.gas), (unsigned int)sample.pa7);
        printf("dust_raw=%u pm25_course_est=%lu.%02lu ug/m3\r\n",
               (unsigned int)sample.dust, dust_estimate / 100UL, dust_estimate % 100UL);
        slow = !slow;
        (void)osDelay(period);
    }
}

static void sensor_entry(void)
{
    const osThreadAttr_t attributes = {
        .name = "ADC_Sensor_Task",
        .stack_size = 4096U,
        .priority = osPriorityNormal,
    };
    if (osThreadNew(sensor_task, NULL, &attributes) == NULL) {
        printf("ADC_Sensor_Task create failed\r\n");
    }
}

APP_FEATURE_INIT(sensor_entry);

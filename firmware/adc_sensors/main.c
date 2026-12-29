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

static void sensor_task(void *argument)
{
    (void)argument;
    uint32_t period = (uint32_t)(((uint64_t)osKernelGetTickFreq() * 200U + 999U) / 1000U) + 1U;
    uint32_t retry_period = osKernelGetTickFreq() + 1U;
    for (;;) {
        AdcSensorStatus status = adc_sensors_init();
        if (status != ADC_SENSORS_OK) {
            printf("ADC2 init failed: %s\r\n", status_text[status]);
            (void)osDelay(retry_period);
            continue;
        }
        printf("ADC2 light=PA5 gas=PA4 dust=PA6 LED=PC8 aux=PA7 dummy=1\r\n");
        AdcSensorSample sample;
        while ((status = adc_sensors_read(&sample)) == ADC_SENSORS_OK) {
            /* Course estimate (0.17 * raw - 0.1), scaled by 100 for integer printf. */
            unsigned long dust_estimate = sample.dust == 0U ? 0UL : 17UL * sample.dust - 10UL;
            printf("light_raw=%u light_adc_pct=%lu gas_raw=%u gas_adc_pct=%lu pa7_raw=%u\r\n",
                   (unsigned int)sample.light, adc_percent(sample.light),
                   (unsigned int)sample.gas, adc_percent(sample.gas), (unsigned int)sample.pa7);
            printf("dust_raw=%u pm25_course_est=%lu.%02lu ug/m3\r\n",
                   (unsigned int)sample.dust, dust_estimate / 100UL, dust_estimate % 100UL);
            (void)osDelay(period);
        }
        printf("ADC2 conversion failed: %s\r\n", status_text[status]);
        (void)osDelay(retry_period);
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

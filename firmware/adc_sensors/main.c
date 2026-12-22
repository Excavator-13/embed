#include <stdint.h>
#include <stdio.h>

#include "adc_sensors.h"
#include "cmsis_os2.h"
#include "ohos_init.h"

static unsigned long adc_percent(uint16_t raw)
{
    return (unsigned long)raw * 100UL / 4095UL;
}

static void sensor_task(void *argument)
{
    (void)argument;
    if (!adc_sensors_init()) {
        printf("ADC2 initialization failed\r\n");
        return;
    }
    printf("ADC2 light=PA5 gas=PA4 dust=PA6 LED=PC8\r\n");
    uint32_t period = (uint32_t)(((uint64_t)osKernelGetTickFreq() * 200U + 999U) / 1000U) + 1U;
    for (;;) {
        AdcSensorSample sample;
        if (!adc_sensors_read(&sample)) {
            printf("ADC2 conversion timeout\r\n");
            return;
        }
        /* Course estimate (0.17 * raw - 0.1), scaled by 100 for integer printf. */
        unsigned long dust_estimate = sample.dust == 0U ? 0UL : 17UL * sample.dust - 10UL;
        printf("light_raw=%u light_adc_pct=%lu gas_raw=%u gas_adc_pct=%lu\r\n",
               (unsigned int)sample.light, adc_percent(sample.light),
               (unsigned int)sample.gas, adc_percent(sample.gas));
        printf("dust_raw=%u pm25_course_est=%lu.%02lu ug/m3\r\n",
               (unsigned int)sample.dust, dust_estimate / 100UL, dust_estimate % 100UL);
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

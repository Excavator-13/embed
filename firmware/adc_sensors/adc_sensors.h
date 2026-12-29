#ifndef ADC_SENSORS_H
#define ADC_SENSORS_H

#include <stdint.h>

typedef enum {
    ADC_SENSORS_OK,
    ADC_SENSORS_DWT_UNAVAILABLE,
    ADC_SENSORS_DWT_STOPPED,
    ADC_SENSORS_CALIBRATION_INIT_TIMEOUT,
    ADC_SENSORS_CALIBRATION_TIMEOUT,
    ADC_SENSORS_LIGHT_TIMEOUT,
    ADC_SENSORS_GAS_TIMEOUT,
    ADC_SENSORS_DUST_TIMEOUT,
    ADC_SENSORS_PA7_TIMEOUT,
} AdcSensorStatus;

typedef struct {
    uint16_t light;
    uint16_t gas;
    uint16_t dust;
    uint16_t pa7;
} AdcSensorSample;

/* ADC2 is owned by this demo. Call read from a single sampling thread. */
AdcSensorStatus adc_sensors_init(void);
AdcSensorStatus adc_sensors_read(AdcSensorSample *sample);

#endif

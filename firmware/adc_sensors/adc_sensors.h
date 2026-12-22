#ifndef ADC_SENSORS_H
#define ADC_SENSORS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t light;
    uint16_t gas;
    uint16_t dust;
} AdcSensorSample;

/* ADC2 is owned by this demo. Call read from a single sampling thread. */
bool adc_sensors_init(void);
bool adc_sensors_read(AdcSensorSample *sample);

#endif

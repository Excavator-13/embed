#ifndef SENSOR_VALUES_H
#define SENSOR_VALUES_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int32_t temperature_centi_c;
    uint32_t humidity_centi_pct;
} Aht20Sample;

typedef struct {
    int32_t t1, t2, t3;
    int32_t p1, p2, p3, p4, p5, p6, p7, p8, p9;
} Bme280Calibration;

typedef struct {
    int32_t temperature_centi_c;
    uint32_t pressure_pa;
} Bme280Sample;

bool aht20_decode(const uint8_t frame[7], Aht20Sample *sample);
bool bme280_calibration_decode(const uint8_t data[24], Bme280Calibration *calibration);
bool bme280_decode(const Bme280Calibration *calibration, const uint8_t data[6], Bme280Sample *sample);

#endif

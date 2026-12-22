#include <assert.h>
#include <stdio.h>

#include "sensor_values.h"

static void test_aht20(void)
{
    uint8_t frame[] = {0x08, 0x80, 0x00, 0x06, 0x00, 0x00, 0xa6};
    Aht20Sample sample;
    assert(aht20_decode(frame, &sample));
    assert(sample.temperature_centi_c == 2500);
    assert(sample.humidity_centi_pct == 5000);

    frame[0] |= 0x80U;
    assert(!aht20_decode(frame, &sample));
    frame[0] = 0;
    assert(!aht20_decode(frame, &sample));
    frame[0] = 0x08U;
    frame[6] ^= 1U;
    assert(!aht20_decode(frame, &sample));

    const uint8_t cold_frame[] = {0x08, 0x00, 0x00, 0x02, 0x00, 0x00, 0x3c};
    assert(aht20_decode(cold_frame, &sample));
    assert(sample.temperature_centi_c == -2500);
    assert(sample.humidity_centi_pct == 0);
}

static void test_bme280(void)
{
    /* Bosch BMP280 datasheet temperature and pressure compensation example.
       BME280 uses the same coefficient layout and equations. */
    uint8_t coefficients[] = {
        0x70, 0x6b, 0x43, 0x67, 0x18, 0xfc, 0x7d, 0x8e,
        0x43, 0xd6, 0xd0, 0x0b, 0x27, 0x0b, 0x8c, 0x00,
        0xf9, 0xff, 0x8c, 0x3c, 0xf8, 0xc6, 0x70, 0x17,
    };
    Bme280Calibration calibration;
    assert(bme280_calibration_decode(coefficients, &calibration));
    assert(calibration.t1 == 27504 && calibration.t3 == -1000);
    assert(calibration.p1 == 36477 && calibration.p2 == -10685 && calibration.p8 == -14600);

    uint8_t data[] = {0x65, 0x5a, 0xc0, 0x7e, 0xed, 0x00};
    Bme280Sample sample;
    assert(bme280_decode(&calibration, data, &sample));
    assert(sample.temperature_centi_c == 2508);
    assert(sample.pressure_pa == 100653);

    data[0] = 0x80;
    data[1] = 0;
    data[2] = 0;
    assert(!bme280_decode(&calibration, data, &sample));
    coefficients[6] = 0;
    coefficients[7] = 0;
    assert(!bme280_calibration_decode(coefficients, &calibration));
}

int main(void)
{
    test_aht20();
    test_bme280();
    puts("AHT20 and BME280 sample tests passed");
    return 0;
}

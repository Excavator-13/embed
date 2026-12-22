#include "sensor_values.h"

bool aht20_decode(const uint8_t frame[7], Aht20Sample *sample)
{
    if ((frame[0] & 0x88U) != 0x08U) {
        return false;
    }
    /* AHT20 CRC-8: initial value 0xff, polynomial 0x31. */
    uint8_t crc = 0xffU;
    for (unsigned int index = 0; index < 6; ++index) {
        crc ^= frame[index];
        for (unsigned int bit = 0; bit < 8; ++bit) {
            crc = (uint8_t)((uint32_t)crc << 1 ^ ((crc & 0x80U) != 0U ? 0x31U : 0U));
        }
    }
    if (crc != frame[6]) {
        return false;
    }
    uint32_t humidity = (uint32_t)frame[1] << 12 | (uint32_t)frame[2] << 4 | frame[3] >> 4;
    uint32_t temperature = (uint32_t)(frame[3] & 0x0fU) << 16 | (uint32_t)frame[4] << 8 | frame[5];
    sample->humidity_centi_pct = (uint32_t)(((uint64_t)humidity * 10000U + 524288U) / 1048576U);
    sample->temperature_centi_c = (int32_t)(((uint64_t)temperature * 20000U + 524288U) / 1048576U) - 5000;
    return true;
}

static int32_t unsigned_word(const uint8_t data[2])
{
    return (int32_t)((uint32_t)data[1] << 8 | data[0]);
}

static int32_t signed_word(const uint8_t data[2])
{
    int32_t word = unsigned_word(data);
    return word >= 32768 ? word - 65536 : word;
}

bool bme280_calibration_decode(const uint8_t data[24], Bme280Calibration *calibration)
{
    Bme280Calibration values = {
        .t1 = unsigned_word(data),
        .t2 = signed_word(data + 2),
        .t3 = signed_word(data + 4),
        .p1 = unsigned_word(data + 6),
        .p2 = signed_word(data + 8),
        .p3 = signed_word(data + 10),
        .p4 = signed_word(data + 12),
        .p5 = signed_word(data + 14),
        .p6 = signed_word(data + 16),
        .p7 = signed_word(data + 18),
        .p8 = signed_word(data + 20),
        .p9 = signed_word(data + 22),
    };
    if (values.p1 == 0 || values.p1 == 65535 || values.t1 == 0 || values.t1 == 65535) {
        return false;
    }
    *calibration = values;
    return true;
}

bool bme280_decode(const Bme280Calibration *c, const uint8_t data[6], Bme280Sample *sample)
{
    uint32_t raw_p = (uint32_t)data[0] << 12 | (uint32_t)data[1] << 4 | data[2] >> 4;
    uint32_t raw_t = (uint32_t)data[3] << 12 | (uint32_t)data[4] << 4 | data[5] >> 4;
    if (raw_p == 0x80000U || raw_t == 0x80000U || c->p1 == 0) {
        return false;
    }

    /* Bosch datasheet floating-point compensation, using the same t_fine
       for both temperature and pressure from the burst read. */
    double var1 = ((double)raw_t / 16384.0 - (double)c->t1 / 1024.0) * c->t2;
    double delta = (double)raw_t / 131072.0 - (double)c->t1 / 8192.0;
    double var2 = delta * delta * c->t3;
    double fine = var1 + var2;
    double temperature = fine / 5120.0;

    var1 = fine / 2.0 - 64000.0;
    var2 = var1 * var1 * c->p6 / 32768.0;
    var2 += var1 * c->p5 * 2.0;
    var2 = var2 / 4.0 + c->p4 * 65536.0;
    var1 = (c->p3 * var1 * var1 / 524288.0 + c->p2 * var1) / 524288.0;
    var1 = (1.0 + var1 / 32768.0) * c->p1;
    if (var1 == 0.0) {
        return false;
    }
    double pressure = (1048576.0 - raw_p - var2 / 4096.0) * 6250.0 / var1;
    var1 = c->p9 * pressure * pressure / 2147483648.0;
    var2 = pressure * c->p8 / 32768.0;
    pressure += (var1 + var2 + c->p7) / 16.0;
    if (!(temperature >= -40.0 && temperature <= 85.0 && pressure >= 0.0 && pressure <= 200000.0)) {
        return false;
    }
    sample->temperature_centi_c = (int32_t)(temperature * 100.0 + (temperature >= 0.0 ? 0.5 : -0.5));
    sample->pressure_pa = (uint32_t)(pressure + 0.5);
    return true;
}

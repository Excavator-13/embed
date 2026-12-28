#ifndef GPIO_I2C_H
#define GPIO_I2C_H

#include <stdbool.h>
#include <stdint.h>

typedef struct SensorBus SensorBus;

extern SensorBus aht20_bus;
extern SensorBus bme280_bus;

bool gpio_i2c_clock_init(void);
void sensor_bus_init(SensorBus *bus);
void sensor_bus_scan(SensorBus *bus, uint8_t expected_address);
void sensor_bus_log(const SensorBus *bus, const char *phase);
bool sensor_bus_write(SensorBus *bus, uint8_t address, uint8_t *data, uint16_t size);
bool sensor_bus_read(SensorBus *bus, uint8_t address, uint8_t *data, uint16_t size);

#endif

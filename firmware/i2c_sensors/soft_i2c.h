#ifndef SOFT_I2C_H
#define SOFT_I2C_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { SOFT_I2C_SCL, SOFT_I2C_SDA } SoftI2cLine;

typedef enum {
    SOFT_I2C_OK,
    SOFT_I2C_SCL_TIMEOUT,
    SOFT_I2C_SCL_HIGH,
    SOFT_I2C_SDA_LOW,
    SOFT_I2C_SDA_HIGH,
    SOFT_I2C_ADDRESS_NACK,
    SOFT_I2C_DATA_NACK,
} SoftI2cStatus;

typedef struct {
    void *context;
    void (*set_line)(void *context, SoftI2cLine line, bool release);
    bool (*get_line)(void *context, SoftI2cLine line);
    void (*delay_us)(uint32_t us);
} SoftI2c;

typedef struct {
    uint16_t scl;
    uint16_t sda;
    unsigned int clocks;
} SoftI2cTrace;

SoftI2cStatus soft_i2c_recover(const SoftI2c *bus, unsigned int *pulses);
SoftI2cStatus soft_i2c_probe(const SoftI2c *bus, uint8_t address, SoftI2cTrace *trace);
SoftI2cStatus soft_i2c_write(const SoftI2c *bus, uint8_t address, const uint8_t *data,
                             size_t size, SoftI2cTrace *trace);
SoftI2cStatus soft_i2c_read(const SoftI2c *bus, uint8_t address, uint8_t *data,
                            size_t size, SoftI2cTrace *trace);

#endif

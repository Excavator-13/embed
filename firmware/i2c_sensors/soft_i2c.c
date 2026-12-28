#include "soft_i2c.h"

#define HALF_PERIOD_US 10U
#define DATA_HOLD_US 1U
#define SCL_TIMEOUT_US 1000U

static void set_line(const SoftI2c *bus, SoftI2cLine line, bool release)
{
    bus->set_line(bus->context, line, release);
}

static bool get_line(const SoftI2c *bus, SoftI2cLine line)
{
    return bus->get_line(bus->context, line);
}

static bool release_clock(const SoftI2c *bus)
{
    set_line(bus, SOFT_I2C_SCL, true);
    for (unsigned int waited = 0U; waited < SCL_TIMEOUT_US; waited += HALF_PERIOD_US) {
        if (get_line(bus, SOFT_I2C_SCL)) {
            return true;
        }
        bus->delay_us(HALF_PERIOD_US);
    }
    return get_line(bus, SOFT_I2C_SCL);
}

static SoftI2cStatus start(const SoftI2c *bus)
{
    set_line(bus, SOFT_I2C_SDA, true);
    if (!release_clock(bus)) {
        return SOFT_I2C_SCL_TIMEOUT;
    }
    bus->delay_us(HALF_PERIOD_US);
    if (!get_line(bus, SOFT_I2C_SDA)) {
        return SOFT_I2C_SDA_LOW;
    }
    set_line(bus, SOFT_I2C_SDA, false);
    bus->delay_us(HALF_PERIOD_US);
    if (get_line(bus, SOFT_I2C_SDA)) {
        set_line(bus, SOFT_I2C_SDA, true);
        return SOFT_I2C_SDA_HIGH;
    }
    set_line(bus, SOFT_I2C_SCL, false);
    bus->delay_us(DATA_HOLD_US);
    return SOFT_I2C_OK;
}

static SoftI2cStatus stop(const SoftI2c *bus)
{
    set_line(bus, SOFT_I2C_SCL, false);
    bus->delay_us(DATA_HOLD_US);
    set_line(bus, SOFT_I2C_SDA, false);
    bus->delay_us(HALF_PERIOD_US);
    bool clock_was_low = !get_line(bus, SOFT_I2C_SCL);
    bool clock_high = release_clock(bus);
    bus->delay_us(HALF_PERIOD_US);
    set_line(bus, SOFT_I2C_SDA, true);
    bus->delay_us(HALF_PERIOD_US);
    if (!clock_high) {
        return SOFT_I2C_SCL_TIMEOUT;
    }
    if (!clock_was_low) {
        return SOFT_I2C_SCL_HIGH;
    }
    return get_line(bus, SOFT_I2C_SDA) ? SOFT_I2C_OK : SOFT_I2C_SDA_LOW;
}

static void trace_bit(SoftI2cTrace *trace, bool scl, bool sda)
{
    if (trace == NULL) {
        return;
    }
    trace->scl = (uint16_t)((trace->scl << 1) | (uint16_t)scl);
    trace->sda = (uint16_t)((trace->sda << 1) | (uint16_t)sda);
    ++trace->clocks;
}

static SoftI2cStatus clock_bit(const SoftI2c *bus, bool release, bool *sda,
                               SoftI2cTrace *trace)
{
    set_line(bus, SOFT_I2C_SDA, release);
    bus->delay_us(HALF_PERIOD_US);
    if (get_line(bus, SOFT_I2C_SCL)) {
        return SOFT_I2C_SCL_HIGH;
    }
    bool clock_high = release_clock(bus);
    if (clock_high) {
        bus->delay_us(HALF_PERIOD_US);
        clock_high = get_line(bus, SOFT_I2C_SCL);
    }
    *sda = get_line(bus, SOFT_I2C_SDA);
    trace_bit(trace, clock_high, *sda);
    set_line(bus, SOFT_I2C_SCL, false);
    bus->delay_us(DATA_HOLD_US);
    return clock_high ? SOFT_I2C_OK : SOFT_I2C_SCL_TIMEOUT;
}

static SoftI2cStatus send_bit(const SoftI2c *bus, bool bit, SoftI2cTrace *trace)
{
    bool sampled;
    SoftI2cStatus status = clock_bit(bus, bit, &sampled, trace);
    if (status != SOFT_I2C_OK || sampled == bit) {
        return status;
    }
    return sampled ? SOFT_I2C_SDA_HIGH : SOFT_I2C_SDA_LOW;
}

static SoftI2cStatus write_byte(const SoftI2c *bus, uint8_t byte, SoftI2cTrace *trace,
                                SoftI2cStatus nack)
{
    for (unsigned int mask = 0x80U; mask != 0U; mask >>= 1) {
        SoftI2cStatus status = send_bit(bus, (byte & mask) != 0U, trace);
        if (status != SOFT_I2C_OK) {
            return status;
        }
    }
    bool sda;
    SoftI2cStatus status = clock_bit(bus, true, &sda, trace);
    return status == SOFT_I2C_OK && sda ? nack : status;
}

static SoftI2cStatus read_byte(const SoftI2c *bus, uint8_t *data, bool last)
{
    uint8_t byte = 0U;
    for (unsigned int bit = 0U; bit < 8U; ++bit) {
        bool sda;
        SoftI2cStatus status = clock_bit(bus, true, &sda, NULL);
        if (status != SOFT_I2C_OK) {
            return status;
        }
        byte = (uint8_t)((byte << 1) | (uint8_t)sda);
    }
    *data = byte;
    return send_bit(bus, last, NULL);
}

static SoftI2cStatus address_device(const SoftI2c *bus, uint8_t address, bool read,
                                    SoftI2cTrace *trace)
{
    return write_byte(bus, (uint8_t)((address << 1) | (uint8_t)read), trace,
                      SOFT_I2C_ADDRESS_NACK);
}

static SoftI2cStatus finish(const SoftI2c *bus, SoftI2cStatus transaction)
{
    SoftI2cStatus stopped = stop(bus);
    return stopped == SOFT_I2C_OK ? transaction : stopped;
}

SoftI2cStatus soft_i2c_recover(const SoftI2c *bus, unsigned int *pulses)
{
    *pulses = 0U;
    set_line(bus, SOFT_I2C_SDA, true);
    if (!release_clock(bus)) {
        return SOFT_I2C_SCL_TIMEOUT;
    }
    bus->delay_us(HALF_PERIOD_US);
    if (get_line(bus, SOFT_I2C_SDA)) {
        return SOFT_I2C_OK;
    }
    while (*pulses < 9U && !get_line(bus, SOFT_I2C_SDA)) {
        set_line(bus, SOFT_I2C_SCL, false);
        bus->delay_us(HALF_PERIOD_US);
        bool clock_was_low = !get_line(bus, SOFT_I2C_SCL);
        ++*pulses;
        if (!release_clock(bus)) {
            return SOFT_I2C_SCL_TIMEOUT;
        }
        if (!clock_was_low) {
            return SOFT_I2C_SCL_HIGH;
        }
        bus->delay_us(HALF_PERIOD_US);
    }
    return stop(bus);
}

SoftI2cStatus soft_i2c_probe(const SoftI2c *bus, uint8_t address, SoftI2cTrace *trace)
{
    return soft_i2c_write(bus, address, NULL, 0U, trace);
}

SoftI2cStatus soft_i2c_write(const SoftI2c *bus, uint8_t address, const uint8_t *data,
                             size_t size, SoftI2cTrace *trace)
{
    *trace = (SoftI2cTrace){0};
    SoftI2cStatus status = start(bus);
    if (status != SOFT_I2C_OK) {
        return status;
    }
    status = address_device(bus, address, false, trace);
    for (size_t index = 0U; index < size && status == SOFT_I2C_OK; ++index) {
        status = write_byte(bus, data[index], NULL, SOFT_I2C_DATA_NACK);
    }
    return finish(bus, status);
}

SoftI2cStatus soft_i2c_read(const SoftI2c *bus, uint8_t address, uint8_t *data,
                            size_t size, SoftI2cTrace *trace)
{
    *trace = (SoftI2cTrace){0};
    SoftI2cStatus status = start(bus);
    if (status != SOFT_I2C_OK) {
        return status;
    }
    status = address_device(bus, address, true, trace);
    for (size_t index = 0U; index < size && status == SOFT_I2C_OK; ++index) {
        status = read_byte(bus, &data[index], index + 1U == size);
    }
    return finish(bus, status);
}

#include "gpio_i2c.h"

#include <stdio.h>

#include "at32f403a_407.h"
#include "soft_i2c.h"

typedef struct {
    gpio_type *port;
    uint16_t pin;
    crm_periph_clock_type clock;
} BusPin;

struct SensorBus {
    unsigned int number;
    BusPin pins[2];
    SoftI2c io;
};

static uint32_t cycles_per_us;

static void delay_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    while ((uint32_t)(DWT->CYCCNT - start) < us * cycles_per_us) {
    }
}

bool gpio_i2c_clock_init(void)
{
    cycles_per_us = system_core_clock / 1000000U;
    if (cycles_per_us == 0U || (DWT->CTRL & DWT_CTRL_NOCYCCNT_Msk) != 0U) {
        return false;
    }
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    uint32_t start = DWT->CYCCNT;
    __NOP();
    __NOP();
    return DWT->CYCCNT != start;
}

static void drive_line(void *context, SoftI2cLine line, bool release)
{
    const SensorBus *bus = context;
    const BusPin *pin = &bus->pins[line];
    if (release) {
        gpio_bits_set(pin->port, pin->pin);
    } else {
        gpio_bits_reset(pin->port, pin->pin);
    }
}

static bool sample_line(void *context, SoftI2cLine line)
{
    const SensorBus *bus = context;
    const BusPin *pin = &bus->pins[line];
    return gpio_input_data_bit_read(pin->port, pin->pin) != RESET;
}

SensorBus aht20_bus = {
    .number = 1U,
    .pins = {
        [SOFT_I2C_SCL] = {GPIOB, GPIO_PINS_6, CRM_GPIOB_PERIPH_CLOCK},
        [SOFT_I2C_SDA] = {GPIOB, GPIO_PINS_7, CRM_GPIOB_PERIPH_CLOCK},
    },
    .io = {&aht20_bus, drive_line, sample_line, delay_us},
};

SensorBus bme280_bus = {
    .number = 3U,
    .pins = {
        [SOFT_I2C_SCL] = {GPIOA, GPIO_PINS_8, CRM_GPIOA_PERIPH_CLOCK},
        [SOFT_I2C_SDA] = {GPIOC, GPIO_PINS_9, CRM_GPIOC_PERIPH_CLOCK},
    },
    .io = {&bme280_bus, drive_line, sample_line, delay_us},
};

void sensor_bus_init(SensorBus *bus)
{
    gpio_init_type config;
    gpio_default_para_init(&config);
    config.gpio_mode = GPIO_MODE_OUTPUT;
    config.gpio_out_type = GPIO_OUTPUT_OPEN_DRAIN;
    config.gpio_drive_strength = GPIO_DRIVE_STRENGTH_MODERATE;
    for (unsigned int line = 0U; line < 2U; ++line) {
        const BusPin *pin = &bus->pins[line];
        crm_periph_clock_enable(pin->clock, AT_TRUE);
        /* Preload the released state before changing the mode. */
        gpio_bits_set(pin->port, pin->pin);
        config.gpio_pins = pin->pin;
        gpio_init(pin->port, &config);
    }
}

static const char *stage(SoftI2cStatus status)
{
    switch (status) {
        case SOFT_I2C_OK: return "ack";
        case SOFT_I2C_SCL_TIMEOUT: return "scl_timeout";
        case SOFT_I2C_SCL_HIGH: return "scl_held_high";
        case SOFT_I2C_SDA_LOW: return "sda_held_low";
        case SOFT_I2C_SDA_HIGH: return "sda_held_high";
        case SOFT_I2C_ADDRESS_NACK: return "address_nack";
        case SOFT_I2C_DATA_NACK: return "data_nack";
    }
    return "unknown";
}

void sensor_bus_log(const SensorBus *bus, const char *phase)
{
    printf("I2C%u gpio lines phase=%s scl=%u sda=%u\r\n", bus->number, phase,
           (unsigned int)sample_line(bus->io.context, SOFT_I2C_SCL),
           (unsigned int)sample_line(bus->io.context, SOFT_I2C_SDA));
}

static void log_address(const SensorBus *bus, const char *operation, uint8_t address,
                        SoftI2cStatus status, const SoftI2cTrace *trace)
{
    char scl[10];
    char sda[10];
    for (unsigned int index = 0U; index < trace->clocks; ++index) {
        unsigned int mask = 1U << (trace->clocks - index - 1U);
        scl[index] = (trace->scl & mask) != 0U ? '1' : '0';
        sda[index] = (trace->sda & mask) != 0U ? '1' : '0';
    }
    scl[trace->clocks] = '\0';
    sda[trace->clocks] = '\0';
    printf("I2C%u gpio %s addr=0x%02x stage=%s clocks=%u scl=%s sda=%s\r\n",
           bus->number, operation, (unsigned int)address, stage(status), trace->clocks, scl, sda);
}

void sensor_bus_scan(SensorBus *bus, uint8_t expected_address)
{
    sensor_bus_log(bus, "before_scan");
    unsigned int pulses;
    SoftI2cStatus status = soft_i2c_recover(&bus->io, &pulses);
    printf("I2C%u gpio recovery clock_attempts=%u stage=%s\r\n",
           bus->number, pulses, status == SOFT_I2C_OK ? "ok" : stage(status));
    sensor_bus_log(bus, "after_recovery");
    if (status != SOFT_I2C_OK) {
        printf("I2C%u gpio scan skipped: bus_not_idle\r\n", bus->number);
        return;
    }

    unsigned int found = 0U;
    for (uint8_t address = 0x03U; address <= 0x77U; ++address) {
        SoftI2cTrace trace;
        status = soft_i2c_probe(&bus->io, address, &trace);
        if (address == 0x03U || address == expected_address || status != SOFT_I2C_ADDRESS_NACK) {
            log_address(bus, "probe", address, status, &trace);
        }
        if (status == SOFT_I2C_OK) {
            ++found;
        } else if (status != SOFT_I2C_ADDRESS_NACK) {
            sensor_bus_log(bus, "scan_aborted");
            return;
        }
    }
    printf("I2C%u gpio scan complete found=%u\r\n", bus->number, found);
}

bool sensor_bus_write(SensorBus *bus, uint8_t address, uint8_t *data, uint16_t size)
{
    SoftI2cTrace trace;
    SoftI2cStatus status = soft_i2c_write(&bus->io, address, data, size, &trace);
    if (status != SOFT_I2C_OK) {
        log_address(bus, "write", address, status, &trace);
        sensor_bus_log(bus, "after_error");
    }
    return status == SOFT_I2C_OK;
}

bool sensor_bus_read(SensorBus *bus, uint8_t address, uint8_t *data, uint16_t size)
{
    SoftI2cTrace trace;
    SoftI2cStatus status = soft_i2c_read(&bus->io, address, data, size, &trace);
    if (status != SOFT_I2C_OK) {
        log_address(bus, "read", address, status, &trace);
        sensor_bus_log(bus, "after_error");
    }
    return status == SOFT_I2C_OK;
}

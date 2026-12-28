#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "cmsis_os2.h"
#include "ohos_init.h"
#include "sensor_values.h"

#ifdef I2C_GPIO_DIAGNOSTICS
#include "gpio_i2c.h"
#else
#include "i2c_application.h"
#endif

#define AHT20_ADDRESS 0x38U
#define BME280_ADDRESS 0x76U

static Bme280Calibration bme280_calibration;

static void delay_ms_rounded(uint32_t ms)
{
    uint32_t ticks = (uint32_t)(((uint64_t)ms * osKernelGetTickFreq() + 999U) / 1000U) + 1U;
    (void)osDelay(ticks);
}

#ifndef I2C_GPIO_DIAGNOSTICS
/* The vendor polling API uses a loop count, not milliseconds. */
#define I2C_POLL_LIMIT 65535U

typedef i2c_handle_type SensorBus;

static i2c_handle_type aht20_bus = { .i2cx = I2C1 };
static i2c_handle_type bme280_bus = { .i2cx = I2C3 };

typedef struct {
    gpio_type *scl_port;
    gpio_type *sda_port;
    uint16_t scl_pin;
    uint16_t sda_pin;
    unsigned int number;
} BusPins;

static const BusPins i2c1_pins = {GPIOB, GPIOB, GPIO_PINS_6, GPIO_PINS_7, 1U};
static const BusPins i2c3_pins = {GPIOA, GPIOC, GPIO_PINS_8, GPIO_PINS_9, 3U};

static const BusPins *bus_pins(const i2c_handle_type *bus)
{
    return bus->i2cx == I2C1 ? &i2c1_pins : &i2c3_pins;
}

static void sensor_bus_log(const SensorBus *bus, const char *phase)
{
    const BusPins *pins = bus_pins(bus);
    flag_status scl = gpio_input_data_bit_read(pins->scl_port, pins->scl_pin);
    flag_status sda = gpio_input_data_bit_read(pins->sda_port, pins->sda_pin);
    printf("I2C%u lines phase=%s scl=%u sda=%u busy=%u\r\n", pins->number, phase,
           (unsigned int)(scl != RESET), (unsigned int)(sda != RESET),
           (unsigned int)(i2c_flag_get(bus->i2cx, I2C_BUSYF_FLAG) != RESET));
}

static void log_transfer_error(const i2c_handle_type *bus, const char *operation,
                               uint16_t address, i2c_status_type status)
{
    const char *stage = "transfer";
    if (status == I2C_ERR_STEP_1) {
        stage = "bus_busy_timeout";
    } else if (status == I2C_ERR_STEP_2) {
        if (bus->error_code == I2C_ERR_START) {
            stage = "start_timeout";
        } else if (bus->error_code == I2C_ERR_ADDR && bus->address_wait_error == I2C_ERR_ACKFAIL) {
            stage = "address_nack";
        } else if (bus->error_code == I2C_ERR_ADDR && bus->address_wait_error == I2C_ERR_TIMEOUT) {
            stage = "address_timeout";
        } else {
            stage = "address";
        }
    }
    sensor_bus_log(bus, "after_error");
    printf("I2C %s addr=0x%02x error=%d detail=%d stage=%s\r\n", operation,
           (unsigned int)(address >> 1), (int)status, (int)bus->error_code, stage);
}

static void configure_bus_pins(const BusPins *pins, gpio_mode_type mode)
{
    gpio_init_type pin;
    gpio_default_para_init(&pin);
    pin.gpio_out_type = GPIO_OUTPUT_OPEN_DRAIN;
    pin.gpio_pull = GPIO_PULL_UP;
    pin.gpio_mode = mode;
    pin.gpio_drive_strength = GPIO_DRIVE_STRENGTH_MODERATE;
    pin.gpio_pins = pins->scl_pin;
    gpio_init(pins->scl_port, &pin);
    pin.gpio_pins = pins->sda_pin;
    gpio_init(pins->sda_port, &pin);
}

/* Override Artery's weak board hook. Both buses run in standard mode. */
void i2c_lowlevel_init(i2c_handle_type *bus)
{
    crm_periph_clock_enable(CRM_IOMUX_PERIPH_CLOCK, AT_TRUE);
    if (bus->i2cx == I2C1) {
        crm_periph_clock_enable(CRM_GPIOB_PERIPH_CLOCK, AT_TRUE);
    } else {
        crm_periph_clock_enable(CRM_GPIOA_PERIPH_CLOCK, AT_TRUE);
        crm_periph_clock_enable(CRM_GPIOC_PERIPH_CLOCK, AT_TRUE);
    }
    configure_bus_pins(bus_pins(bus), GPIO_MODE_MUX);
    i2c_init(bus->i2cx, I2C_FSMODE_DUTY_2_1, 100000U);
    i2c_own_address1_set(bus->i2cx, I2C_ADDRESS_MODE_7BIT, 0U);
}

static void sensor_bus_init(SensorBus *bus)
{
    i2c_config(bus);
}

static void recover_bus(i2c_handle_type *bus, const BusPins *pins)
{
    i2c_enable(bus->i2cx, AT_FALSE);
    /* A high latch releases an open-drain output. Never drive either wire high. */
    gpio_bits_set(pins->scl_port, pins->scl_pin);
    gpio_bits_set(pins->sda_port, pins->sda_pin);
    configure_bus_pins(pins, GPIO_MODE_OUTPUT);

    unsigned int pulses = 0U;
    while (pulses < 9U && gpio_input_data_bit_read(pins->sda_port, pins->sda_pin) == RESET &&
           gpio_input_data_bit_read(pins->scl_port, pins->scl_pin) != RESET) {
        gpio_bits_reset(pins->scl_port, pins->scl_pin);
        delay_ms_rounded(1U);
        gpio_bits_set(pins->scl_port, pins->scl_pin);
        delay_ms_rounded(1U);
        ++pulses;
    }
    if (gpio_input_data_bit_read(pins->scl_port, pins->scl_pin) != RESET &&
        gpio_input_data_bit_read(pins->sda_port, pins->sda_pin) != RESET) {
        /* Form a STOP once both lines can be released. */
        gpio_bits_reset(pins->scl_port, pins->scl_pin);
        gpio_bits_reset(pins->sda_port, pins->sda_pin);
        delay_ms_rounded(1U);
        gpio_bits_set(pins->scl_port, pins->scl_pin);
        delay_ms_rounded(1U);
        gpio_bits_set(pins->sda_port, pins->sda_pin);
        delay_ms_rounded(1U);
    }
    i2c_config(bus);
    printf("I2C%u recovery clock_attempts=%u\r\n", pins->number, pulses);
    sensor_bus_log(bus, "after_recovery");
}

static void sensor_bus_scan(SensorBus *bus, uint8_t expected_address)
{
    (void)expected_address;
    const BusPins *pins = bus_pins(bus);
    sensor_bus_log(bus, "before_scan");
    if (gpio_input_data_bit_read(pins->scl_port, pins->scl_pin) != RESET &&
        gpio_input_data_bit_read(pins->sda_port, pins->sda_pin) == RESET) {
        recover_bus(bus, pins);
    }
    if (gpio_input_data_bit_read(pins->scl_port, pins->scl_pin) == RESET ||
        gpio_input_data_bit_read(pins->sda_port, pins->sda_pin) == RESET ||
        i2c_flag_get(bus->i2cx, I2C_BUSYF_FLAG) != RESET) {
        printf("I2C%u scan skipped: bus_not_idle\r\n", pins->number);
        return;
    }

    unsigned int found = 0U;
    for (unsigned int address = 0x03U; address <= 0x77U; ++address) {
        uint16_t wire_address = (uint16_t)(address << 1);
        i2c_status_type status = i2c_probe_address(bus, wire_address, I2C_POLL_LIMIT);
        if (status == I2C_OK) {
            ++found;
            printf("I2C%u scan ack addr=0x%02x\r\n", pins->number, address);
        } else if (status != I2C_ERR_STEP_2 || bus->error_code != I2C_ERR_ADDR ||
                   bus->address_wait_error != I2C_ERR_ACKFAIL) {
            log_transfer_error(bus, "scan_aborted", wire_address, status);
            return;
        }
    }
    printf("I2C%u scan complete found=%u\r\n", pins->number, found);
}

static bool sensor_bus_write(SensorBus *bus, uint8_t address, uint8_t *data, uint16_t size)
{
    uint16_t wire_address = (uint16_t)((unsigned int)address << 1);
    i2c_status_type status = i2c_master_transmit(bus, wire_address, data, size, I2C_POLL_LIMIT);
    if (status != I2C_OK) {
        log_transfer_error(bus, "write", wire_address, status);
        return false;
    }
    return true;
}

static bool sensor_bus_read(SensorBus *bus, uint8_t address, uint8_t *data, uint16_t size)
{
    uint16_t wire_address = (uint16_t)((unsigned int)address << 1);
    i2c_status_type status = i2c_master_receive(bus, wire_address, data, size, I2C_POLL_LIMIT);
    if (status != I2C_OK) {
        log_transfer_error(bus, "read", wire_address, status);
        return false;
    }
    return true;
}
#endif

static bool aht20_status(uint8_t *status)
{
    uint8_t command = 0x71U;
    return sensor_bus_write(&aht20_bus, AHT20_ADDRESS, &command, 1) &&
           sensor_bus_read(&aht20_bus, AHT20_ADDRESS, status, 1);
}

static bool aht20_init(void)
{
    sensor_bus_init(&aht20_bus);
    delay_ms_rounded(100U);
    sensor_bus_log(&aht20_bus, "before_transfer");
    uint8_t status;
    if (!aht20_status(&status)) {
        return false;
    }
    if ((status & 0x88U) != 0x08U) {
        uint8_t reset = 0xbaU;
        uint8_t calibrate[] = { 0xbeU, 0x08U, 0x00U };
        if (!sensor_bus_write(&aht20_bus, AHT20_ADDRESS, &reset, 1)) {
            return false;
        }
        delay_ms_rounded(20U);
        if (!sensor_bus_write(&aht20_bus, AHT20_ADDRESS, calibrate, sizeof(calibrate))) {
            return false;
        }
        delay_ms_rounded(40U);
        if (!aht20_status(&status)) {
            return false;
        }
    }
    return (status & 0x88U) == 0x08U;
}

static bool aht20_sample(Aht20Sample *sample)
{
    uint8_t trigger[] = { 0xacU, 0x33U, 0x00U };
    if (!sensor_bus_write(&aht20_bus, AHT20_ADDRESS, trigger, sizeof(trigger))) {
        return false;
    }
    delay_ms_rounded(80U);
    for (unsigned int retry = 0; retry < 5; ++retry) {
        uint8_t status;
        if (!sensor_bus_read(&aht20_bus, AHT20_ADDRESS, &status, 1)) {
            return false;
        }
        if ((status & 0x80U) == 0U) {
            uint8_t frame[7];
            return sensor_bus_read(&aht20_bus, AHT20_ADDRESS, frame, sizeof(frame)) &&
                   aht20_decode(frame, sample);
        }
        delay_ms_rounded(20U);
    }
    return false;
}

static bool bme280_read(uint8_t reg, uint8_t *data, uint16_t size)
{
    /* The course driver selects the 8-bit register, then reads the result. */
    return sensor_bus_write(&bme280_bus, BME280_ADDRESS, &reg, 1) &&
           sensor_bus_read(&bme280_bus, BME280_ADDRESS, data, size);
}

static bool bme280_write(uint8_t reg, uint8_t value)
{
    uint8_t command[] = { reg, value };
    return sensor_bus_write(&bme280_bus, BME280_ADDRESS, command, sizeof(command));
}

static bool bme280_init(void)
{
    sensor_bus_init(&bme280_bus);
    sensor_bus_log(&bme280_bus, "before_transfer");
    uint8_t id;
    if (!bme280_read(0xd0U, &id, 1)) {
        return false;
    }
    if (id != 0x60U) {
        printf("BME280 chip_id=0x%02x expected=0x60\r\n", (unsigned int)id);
        return false;
    }
    if (!bme280_write(0xe0U, 0xb6U)) {
        return false;
    }
    delay_ms_rounded(10U);
    uint8_t status;
    if (!bme280_read(0xf3U, &status, 1) || (status & 1U) != 0U) {
        return false;
    }
    uint8_t coefficients[24];
    return bme280_read(0x88U, coefficients, sizeof(coefficients)) &&
           bme280_calibration_decode(coefficients, &bme280_calibration) &&
           bme280_write(0xf2U, 0U) && bme280_write(0xf5U, 0U);
}

static bool bme280_sample(Bme280Sample *sample)
{
    /* Forced measurement, temperature and pressure oversampling x1. */
    if (!bme280_write(0xf4U, 0x25U)) {
        return false;
    }
    delay_ms_rounded(15U);
    uint8_t status;
    uint8_t data[6];
    return bme280_read(0xf3U, &status, 1) && (status & 0x09U) == 0U &&
           bme280_read(0xf7U, data, sizeof(data)) && bme280_decode(&bme280_calibration, data, sample);
}

static void sensor_task(void *argument)
{
    (void)argument;
#ifdef I2C_GPIO_DIAGNOSTICS
    printf("I2C GPIO diagnostics: AHT20 I2C1 PB6/PB7 0x38, BME280 I2C3 PA8/PC9 0x76\r\n");
    if (!gpio_i2c_clock_init()) {
        printf("I2C GPIO timing init failed: DWT unavailable\r\n");
        (void)osThreadExit();
        return;
    }
#else
    crm_periph_clock_enable(CRM_I2C1_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_I2C3_PERIPH_CLOCK, AT_TRUE);
    printf("AHT20 I2C1 0x38; BME280 I2C3 0x76\r\n");
#endif
    sensor_bus_init(&aht20_bus);
    sensor_bus_init(&bme280_bus);
    delay_ms_rounded(100U);
    sensor_bus_scan(&aht20_bus, AHT20_ADDRESS);
    sensor_bus_scan(&bme280_bus, BME280_ADDRESS);
    bool aht_ready = false;
    bool bme_ready = false;
    for (;;) {
        Aht20Sample aht;
        Bme280Sample bme;
        if (!aht_ready) {
            aht_ready = aht20_init();
        }
        if (aht_ready && aht20_sample(&aht)) {
            printf("AHT20 temp_centi_c=%ld humidity_centi_pct=%lu\r\n",
                   (long)aht.temperature_centi_c, (unsigned long)aht.humidity_centi_pct);
        } else {
            printf("AHT20 sample failed\r\n");
            aht_ready = false;
        }
        if (!bme_ready) {
            bme_ready = bme280_init();
        }
        if (bme_ready && bme280_sample(&bme)) {
            printf("BME280 temp_centi_c=%ld pressure_pa=%lu\r\n",
                   (long)bme.temperature_centi_c, (unsigned long)bme.pressure_pa);
        } else {
            printf("BME280 sample failed\r\n");
            bme_ready = false;
        }
        delay_ms_rounded(500U);
    }
}

static void sensor_entry(void)
{
    const osThreadAttr_t attributes = {
        .name = "I2C_Sensor_Task",
        .stack_size = 4096U,
        .priority = osPriorityNormal,
    };
    if (osThreadNew(sensor_task, NULL, &attributes) == NULL) {
        printf("I2C_Sensor_Task create failed\r\n");
    }
}

APP_FEATURE_INIT(sensor_entry);

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "cmsis_os2.h"
#include "i2c_application.h"
#include "ohos_init.h"
#include "sensor_values.h"

#define AHT20_ADDRESS (0x38U << 1)
#define BME280_ADDRESS (0x76U << 1)
/* The vendor polling API uses a loop count, not milliseconds. */
#define I2C_POLL_LIMIT 65535U

static i2c_handle_type aht20_bus = { .i2cx = I2C1 };
static i2c_handle_type bme280_bus = { .i2cx = I2C3 };
static Bme280Calibration bme280_calibration;

static void delay_ms_rounded(uint32_t ms)
{
    uint32_t ticks = (uint32_t)(((uint64_t)ms * osKernelGetTickFreq() + 999U) / 1000U) + 1U;
    (void)osDelay(ticks);
}

/* Override Artery's weak board hook. Course schematic: I2C1 PB6/PB7,
   I2C3 PA8/PC9. Both buses run in standard mode. */
void i2c_lowlevel_init(i2c_handle_type *bus)
{
    gpio_init_type pin;
    gpio_default_para_init(&pin);
    pin.gpio_out_type = GPIO_OUTPUT_OPEN_DRAIN;
    pin.gpio_pull = GPIO_PULL_UP;
    pin.gpio_mode = GPIO_MODE_MUX;
    pin.gpio_drive_strength = GPIO_DRIVE_STRENGTH_MODERATE;
    crm_periph_clock_enable(CRM_IOMUX_PERIPH_CLOCK, AT_TRUE);
    if (bus->i2cx == I2C1) {
        crm_periph_clock_enable(CRM_GPIOB_PERIPH_CLOCK, AT_TRUE);
        pin.gpio_pins = GPIO_PINS_6 | GPIO_PINS_7;
        gpio_init(GPIOB, &pin);
    } else {
        crm_periph_clock_enable(CRM_GPIOA_PERIPH_CLOCK, AT_TRUE);
        crm_periph_clock_enable(CRM_GPIOC_PERIPH_CLOCK, AT_TRUE);
        pin.gpio_pins = GPIO_PINS_8;
        gpio_init(GPIOA, &pin);
        pin.gpio_pins = GPIO_PINS_9;
        gpio_init(GPIOC, &pin);
    }
    i2c_init(bus->i2cx, I2C_FSMODE_DUTY_2_1, 100000U);
    i2c_own_address1_set(bus->i2cx, I2C_ADDRESS_MODE_7BIT, 0U);
}

static bool write_bytes(i2c_handle_type *bus, uint16_t address, uint8_t *data, uint16_t size)
{
    i2c_status_type status = i2c_master_transmit(bus, address, data, size, I2C_POLL_LIMIT);
    if (status != I2C_OK) {
        printf("I2C write addr=0x%02x error=%d\r\n", (unsigned int)(address >> 1), (int)status);
        return false;
    }
    return true;
}

static bool read_bytes(i2c_handle_type *bus, uint16_t address, uint8_t *data, uint16_t size)
{
    i2c_status_type status = i2c_master_receive(bus, address, data, size, I2C_POLL_LIMIT);
    if (status != I2C_OK) {
        printf("I2C read addr=0x%02x error=%d\r\n", (unsigned int)(address >> 1), (int)status);
        return false;
    }
    return true;
}

static bool aht20_status(uint8_t *status)
{
    uint8_t command = 0x71U;
    return write_bytes(&aht20_bus, AHT20_ADDRESS, &command, 1) &&
           read_bytes(&aht20_bus, AHT20_ADDRESS, status, 1);
}

static bool aht20_init(void)
{
    i2c_config(&aht20_bus);
    delay_ms_rounded(100U);
    uint8_t status;
    if (!aht20_status(&status)) {
        return false;
    }
    if ((status & 0x88U) != 0x08U) {
        uint8_t reset = 0xbaU;
        uint8_t calibrate[] = { 0xbeU, 0x08U, 0x00U };
        if (!write_bytes(&aht20_bus, AHT20_ADDRESS, &reset, 1)) {
            return false;
        }
        delay_ms_rounded(20U);
        if (!write_bytes(&aht20_bus, AHT20_ADDRESS, calibrate, sizeof(calibrate))) {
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
    if (!write_bytes(&aht20_bus, AHT20_ADDRESS, trigger, sizeof(trigger))) {
        return false;
    }
    delay_ms_rounded(80U);
    for (unsigned int retry = 0; retry < 5; ++retry) {
        uint8_t status;
        if (!read_bytes(&aht20_bus, AHT20_ADDRESS, &status, 1)) {
            return false;
        }
        if ((status & 0x80U) == 0U) {
            uint8_t frame[7];
            return read_bytes(&aht20_bus, AHT20_ADDRESS, frame, sizeof(frame)) &&
                   aht20_decode(frame, sample);
        }
        delay_ms_rounded(20U);
    }
    return false;
}

static bool bme280_read(uint8_t reg, uint8_t *data, uint16_t size)
{
    /* The course driver selects the 8-bit register, then reads the result. */
    return write_bytes(&bme280_bus, BME280_ADDRESS, &reg, 1) &&
           read_bytes(&bme280_bus, BME280_ADDRESS, data, size);
}

static bool bme280_write(uint8_t reg, uint8_t value)
{
    uint8_t command[] = { reg, value };
    return write_bytes(&bme280_bus, BME280_ADDRESS, command, sizeof(command));
}

static bool bme280_init(void)
{
    i2c_config(&bme280_bus);
    uint8_t id;
    if (!bme280_read(0xd0U, &id, 1) || id != 0x60U || !bme280_write(0xe0U, 0xb6U)) {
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
    crm_periph_clock_enable(CRM_I2C1_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_I2C3_PERIPH_CLOCK, AT_TRUE);
    printf("AHT20 I2C1 0x38; BME280 I2C3 0x76\r\n");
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

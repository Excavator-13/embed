#include <assert.h>
#include <stdio.h>

#include "soft_i2c.h"

typedef struct {
    bool released[2];
    bool master_bits[32];
    unsigned int rising_edges;
    unsigned int starts;
    unsigned int stops;
    unsigned int stretch_clock;
    unsigned int stretch_reads;
    unsigned int delayed_us;
    unsigned int release_sda_at;
    uint32_t slave_low_on_clock;
    bool scl_stuck_low;
} SimulatedBus;

static void set_line(void *context, SoftI2cLine line, bool release)
{
    SimulatedBus *bus = context;
    if (bus->released[line] == release) {
        return;
    }
    if (line == SOFT_I2C_SCL && release) {
        assert(bus->rising_edges < sizeof(bus->master_bits) / sizeof(bus->master_bits[0]));
        bus->master_bits[bus->rising_edges++] = bus->released[SOFT_I2C_SDA];
    }
    if (line == SOFT_I2C_SDA && bus->released[SOFT_I2C_SCL] && !bus->scl_stuck_low) {
        if (release) {
            ++bus->stops;
        } else {
            ++bus->starts;
        }
    }
    bus->released[line] = release;
}

static bool get_line(void *context, SoftI2cLine line)
{
    SimulatedBus *bus = context;
    if (line == SOFT_I2C_SCL) {
        if (!bus->released[line] || bus->scl_stuck_low) {
            return false;
        }
        if (bus->rising_edges == bus->stretch_clock && bus->stretch_reads > 0U) {
            --bus->stretch_reads;
            return false;
        }
        return true;
    }
    if (!bus->released[line] || bus->rising_edges < bus->release_sda_at) {
        return false;
    }
    return (bus->slave_low_on_clock & (UINT32_C(1) << bus->rising_edges)) == 0U;
}

static SimulatedBus *timed_bus;

static void delay_us(uint32_t duration)
{
    timed_bus->delayed_us += duration;
}

static SoftI2c connect_bus(SimulatedBus *bus)
{
    bus->released[SOFT_I2C_SCL] = true;
    bus->released[SOFT_I2C_SDA] = true;
    timed_bus = bus;
    return (SoftI2c){bus, set_line, get_line, delay_us};
}

static uint8_t transmitted_byte(const SimulatedBus *bus, unsigned int offset)
{
    uint8_t byte = 0U;
    for (unsigned int bit = 0U; bit < 8U; ++bit) {
        byte = (uint8_t)((byte << 1) | (uint8_t)bus->master_bits[offset + bit]);
    }
    return byte;
}

static void assert_stopped(const SimulatedBus *bus)
{
    assert(bus->starts == 1U && bus->stops == 1U);
    assert(bus->released[SOFT_I2C_SCL] && bus->released[SOFT_I2C_SDA]);
}

static void test_scan_and_clock_stretch(void)
{
    SimulatedBus bus = { .stretch_clock = 1U, .stretch_reads = 3U };
    SoftI2c io = connect_bus(&bus);
    SoftI2cTrace trace;
    assert(soft_i2c_probe(&io, 0x03U, &trace) == SOFT_I2C_ADDRESS_NACK);
    assert(trace.clocks == 9U && trace.scl == 0x1ffU && trace.sda == 0x00dU);
    assert(bus.stretch_reads == 0U && bus.delayed_us > 220U);
    assert(transmitted_byte(&bus, 0U) == 0x06U);
    assert_stopped(&bus);

    bus = (SimulatedBus){ .slave_low_on_clock = UINT32_C(1) << 9 };
    io = connect_bus(&bus);
    assert(soft_i2c_probe(&io, 0x38U, &trace) == SOFT_I2C_OK);
    assert(trace.clocks == 9U && trace.scl == 0x1ffU && trace.sda == 0x0e0U);
    assert_stopped(&bus);
}

static void test_payload_write(void)
{
    SimulatedBus bus = { .slave_low_on_clock = (UINT32_C(1) << 9) | (UINT32_C(1) << 18) };
    SoftI2c io = connect_bus(&bus);
    SoftI2cTrace trace;
    uint8_t command[] = {0xf4U, 0x25U};
    assert(soft_i2c_write(&io, 0x76U, command, sizeof(command), &trace) == SOFT_I2C_DATA_NACK);
    assert(transmitted_byte(&bus, 0U) == 0xecU);
    assert(transmitted_byte(&bus, 9U) == 0xf4U);
    assert(transmitted_byte(&bus, 18U) == 0x25U);
    assert_stopped(&bus);
}

static void test_read_ack_and_final_nack(void)
{
    /* Slave drives address ACK, then bytes 0x60 and 0xa5. */
    SimulatedBus bus = {
        .slave_low_on_clock = (UINT32_C(1) << 9) | (UINT32_C(1) << 10) |
                              (UINT32_C(0x1f) << 13) | (UINT32_C(1) << 20) |
                              (UINT32_C(3) << 22) | (UINT32_C(1) << 25),
    };
    SoftI2c io = connect_bus(&bus);
    SoftI2cTrace trace;
    uint8_t data[2];
    assert(soft_i2c_read(&io, 0x76U, data, sizeof(data), &trace) == SOFT_I2C_OK);
    assert(transmitted_byte(&bus, 0U) == 0xedU);
    assert(data[0] == 0x60U && data[1] == 0xa5U);
    assert(!bus.master_bits[17] && bus.master_bits[26]);
    assert_stopped(&bus);
}

static void test_stuck_and_recovery(void)
{
    SimulatedBus bus = { .scl_stuck_low = true };
    SoftI2c io = connect_bus(&bus);
    SoftI2cTrace trace;
    unsigned int pulses;
    assert(soft_i2c_probe(&io, 0x03U, &trace) == SOFT_I2C_SCL_TIMEOUT);
    assert(trace.clocks == 0U && bus.delayed_us == 1000U);
    assert(soft_i2c_recover(&io, &pulses) == SOFT_I2C_SCL_TIMEOUT);
    assert(pulses == 0U && bus.rising_edges == 0U);

    bus = (SimulatedBus){ .stretch_clock = 1U, .stretch_reads = 101U };
    io = connect_bus(&bus);
    assert(soft_i2c_probe(&io, 0x03U, &trace) == SOFT_I2C_SCL_TIMEOUT);
    assert(trace.clocks == 1U && trace.scl == 0U);
    assert_stopped(&bus);

    bus = (SimulatedBus){ .release_sda_at = 3U };
    io = connect_bus(&bus);
    assert(soft_i2c_probe(&io, 0x03U, &trace) == SOFT_I2C_SDA_LOW);
    assert(trace.clocks == 0U);
    assert(soft_i2c_recover(&io, &pulses) == SOFT_I2C_OK);
    assert(pulses == 3U && bus.stops == 1U);

    bus = (SimulatedBus){ .release_sda_at = 99U };
    io = connect_bus(&bus);
    assert(soft_i2c_recover(&io, &pulses) == SOFT_I2C_SDA_LOW);
    assert(pulses == 9U);
    assert(bus.released[SOFT_I2C_SCL] && bus.released[SOFT_I2C_SDA]);
}

int main(void)
{
    test_scan_and_clock_stretch();
    test_payload_write();
    test_read_ack_and_final_nack();
    test_stuck_and_recovery();
    puts("soft I2C tests passed");
    return 0;
}

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>

#include "motor_logic.h"

static void test_commands(void)
{
    MotorCommand command;
    assert(motor_parse_command("run 4 -20 3000", &command));
    assert(command.type == MOTOR_COMMAND_RUN && command.wheel == 3U &&
           command.pwm == -20 && command.duration_ms == 3000U);
    assert(motor_parse_command("run 1 +80 1000", &command));
    assert(command.wheel == 0U && command.pwm == 80);
    assert(motor_parse_command("run 4 -80 1000", &command));
    assert(command.wheel == 3U && command.pwm == -80);
    assert(motor_parse_command("stop", &command) && command.type == MOTOR_COMMAND_STOP);
    assert(motor_parse_command("status", &command) && command.type == MOTOR_COMMAND_STATUS);
    assert(motor_parse_command("cal 4 11540 3", &command));
    assert(command.type == MOTOR_COMMAND_CALIBRATE && command.counts == 11540U && command.turns == 3U);

    const char *invalid[] = {
        "run 0 20 1000", "run 5 20 1000", "run 4 81 1000", "run 4 -81 1000",
        "run 4 0 1000", "run 4 20 3001", "run 4 20 0", "run 4 20 -1",
        "run4 20 1000", "run 4+20 1000", "run 4 20 1000 extra", "run 4 20",
        "run 4 9999999999999999999999999 1000", "cal 4 0 3", "cal 4 2 3",
        "cal 4 123 0", "cal 5 123 1", "STOP", "",
    };
    for (unsigned int i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        assert(!motor_parse_command(invalid[i], &command));
    }
}

static void test_pwm_and_encoder(void)
{
    assert(motor_duty_compare(20) == 800U);
    assert(motor_duty_compare(-30) == 1200U);
    assert(motor_duty_compare(40) == 1600U);
    assert(motor_duty_compare(0) == 0U);
    assert(motor_duty_compare(INT16_MIN) == 0U);
    assert(motor_duty_compare(80) == 3200U);
    assert(motor_duty_compare(-80) == 3200U);
    assert(motor_duty_compare(81) == 0U);
    assert(motor_duty_compare(-81) == 0U);
    assert(encoder_delta(10U, 3U) == 7);
    assert(encoder_delta(3U, 10U) == -7);
    assert(encoder_delta(3U, UINT32_MAX - 2U) == 6);
    assert(encoder_delta(UINT32_MAX - 2U, 3U) == -6);
    assert(encoder_delta(0x80000000U, 0U) == INT32_MIN);
}

static void test_measurements(void)
{
    /* Prior captured counts are calculation fixtures only. The new x2
       firmware must be calibrated on the actual wheel before using RPM. */
    MotorCalibration calibration = {11540U, 3U};
    double cps = encoder_counts_per_second(-2212, 3000U, 1000U);
    assert(fabs(cps + 737.3333333) < 0.0001);
    assert(fabs(encoder_rpm(cps, calibration) + 11.5008666) < 0.001);
    assert(fabs(encoder_distance_mm(-2212, calibration, 100.0) + 180.6538) < 0.1);
    assert(encoder_counts_per_second(0, 500U, 1000U) == 0.0);
    assert(encoder_rpm(0.0, calibration) == 0.0);
    assert(fabs(encoder_distance_mm(11540, calibration, 100.0) - 942.477796) < 0.0001);
}

int main(void)
{
    test_commands();
    test_pwm_and_encoder();
    test_measurements();
    puts("Motor command, PWM and encoder tests passed");
    return 0;
}

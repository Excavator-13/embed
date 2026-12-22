#include "motor_logic.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static bool parse_number(const char **cursor, long min, long max, long *value)
{
    const char *start = *cursor;
    if (*start != ' ') {
        return false;
    }
    while (*start == ' ') {
        ++start;
    }
    if ((*start < '0' || *start > '9') && *start != '-' && *start != '+') {
        return false;
    }
    char *end;
    errno = 0;
    long number = strtol(start, &end, 10);
    if (start == end || errno == ERANGE || number < min || number > max) {
        return false;
    }
    *cursor = end;
    *value = number;
    return true;
}

bool motor_parse_command(const char *line, MotorCommand *command)
{
    MotorCommand result = {0};
    if (strcmp(line, "stop") == 0) {
        result.type = MOTOR_COMMAND_STOP;
    } else if (strcmp(line, "status") == 0) {
        result.type = MOTOR_COMMAND_STATUS;
    } else if (strncmp(line, "run", 3) == 0) {
        const char *cursor = line + 3;
        long wheel, pwm, duration;
        if (!parse_number(&cursor, 1, MOTOR_COUNT, &wheel) ||
            !parse_number(&cursor, -MOTOR_RUN_LIMIT, MOTOR_RUN_LIMIT, &pwm) || pwm == 0 ||
            !parse_number(&cursor, 1, MOTOR_MAX_DURATION_MS, &duration) || *cursor != '\0') {
            return false;
        }
        result.type = MOTOR_COMMAND_RUN;
        result.wheel = (uint8_t)(wheel - 1);
        result.pwm = (int16_t)pwm;
        result.duration_ms = (uint32_t)duration;
    } else if (strncmp(line, "cal", 3) == 0) {
        const char *cursor = line + 3;
        long wheel, counts, turns;
        if (!parse_number(&cursor, 1, MOTOR_COUNT, &wheel) ||
            !parse_number(&cursor, 1, 10000000, &counts) ||
            !parse_number(&cursor, 1, 1000, &turns) || counts < turns || *cursor != '\0') {
            return false;
        }
        result.type = MOTOR_COMMAND_CALIBRATE;
        result.wheel = (uint8_t)(wheel - 1);
        result.counts = (uint32_t)counts;
        result.turns = (uint32_t)turns;
    } else {
        return false;
    }
    *command = result;
    return true;
}

uint32_t motor_duty_compare(int16_t pwm)
{
    if (pwm < -MOTOR_RUN_LIMIT || pwm > MOTOR_RUN_LIMIT) {
        return 0U;
    }
    uint32_t magnitude = (uint32_t)(pwm < 0 ? -pwm : pwm);
    return magnitude * MOTOR_PWM_PERIOD / 100U;
}

int32_t encoder_delta(uint32_t current, uint32_t previous)
{
    uint32_t delta = current - previous;
    if (delta <= INT32_MAX) {
        return (int32_t)delta;
    }
    return -1 - (int32_t)(UINT32_MAX - delta);
}

double encoder_counts_per_second(int32_t delta, uint32_t elapsed_ticks, uint32_t tick_hz)
{
    return elapsed_ticks == 0U ? 0.0 : (double)delta * tick_hz / elapsed_ticks;
}

double encoder_rpm(double counts_per_second, MotorCalibration calibration)
{
    if (calibration.counts == 0U || calibration.turns == 0U) {
        return 0.0;
    }
    return counts_per_second * 60.0 * calibration.turns / calibration.counts;
}

double encoder_distance_mm(int32_t count, MotorCalibration calibration, double diameter_mm)
{
    if (calibration.counts == 0U || calibration.turns == 0U) {
        return 0.0;
    }
    return (double)count * calibration.turns * 3.141592653589793 * diameter_mm / calibration.counts;
}

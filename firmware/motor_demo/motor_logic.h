#ifndef MOTOR_LOGIC_H
#define MOTOR_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#define MOTOR_COUNT 4U
#define MOTOR_PWM_PERIOD 4000U
#define MOTOR_RUN_LIMIT 40
#define MOTOR_MAX_DURATION_MS 3000U

typedef enum {
    MOTOR_COMMAND_INVALID,
    MOTOR_COMMAND_RUN,
    MOTOR_COMMAND_STOP,
    MOTOR_COMMAND_STATUS,
    MOTOR_COMMAND_CALIBRATE,
} MotorCommandType;

typedef struct {
    MotorCommandType type;
    uint8_t wheel;
    int16_t pwm;
    uint32_t duration_ms;
    uint32_t counts;
    uint32_t turns;
} MotorCommand;

typedef struct {
    uint32_t counts;
    uint32_t turns;
} MotorCalibration;

bool motor_parse_command(const char *line, MotorCommand *command);
uint32_t motor_duty_compare(int16_t pwm);
int32_t encoder_delta(uint32_t current, uint32_t previous);
double encoder_counts_per_second(int32_t delta, uint32_t elapsed_ticks, uint32_t tick_hz);
double encoder_rpm(double counts_per_second, MotorCalibration calibration);
double encoder_distance_mm(int32_t count, MotorCalibration calibration, double diameter_mm);

#endif

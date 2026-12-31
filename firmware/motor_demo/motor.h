#ifndef MOTOR_H
#define MOTOR_H

#include <stdbool.h>
#include <stdint.h>
#include "motor_logic.h"

#define MOTOR_PWM_HZ 15000U

typedef enum {
    MOTOR_RUNNING,
    MOTOR_STOP_COMMAND,
    MOTOR_STOP_TMR6,
    MOTOR_STOP_SOFTWARE_TIMEOUT,
    MOTOR_STOP_RX_ERROR,
    MOTOR_STOP_TX_TIMEOUT,
} MotorState;

bool motor_init(void);
/* A single wheel, bounded duration and signed duty percentage. */
bool motor_run(uint8_t wheel, int16_t pwm, uint32_t duration_ms);
bool motor_run_group(const int16_t pwm[MOTOR_COUNT], uint32_t duration_ms);
bool motor_renew(uint32_t remaining_ms);
/* Return the state after stopping, preserving the first stop of each run. */
MotorState motor_stop(MotorState reason);
MotorState motor_state(void);

#endif

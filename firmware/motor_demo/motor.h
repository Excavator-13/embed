#ifndef MOTOR_H
#define MOTOR_H

#include <stdbool.h>
#include <stdint.h>

bool motor_init(void);
/* A single wheel, bounded duration and signed duty percentage. */
bool motor_run(uint8_t wheel, int16_t pwm, uint32_t duration_ms);
void motor_stop(void);
bool motor_is_running(void);

#endif

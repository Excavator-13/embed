#ifndef MOTOR_ENCODER_H
#define MOTOR_ENCODER_H

#include "motor_logic.h"

void encoder_init(void);
void encoder_snapshot(uint32_t counts[MOTOR_COUNT]);

#endif

#ifndef ANTI_THEFT_GUARD_H
#define ANTI_THEFT_GUARD_H

#include "motor_logic.h"

#define GUARD_THRESHOLD 200U

typedef enum { DISARMED, ARMED, ALARM } Mode;
typedef enum { NONE, LOCK, UNLOCK, STATUS, INVALID } Command;

typedef struct {
    char text[8];
    unsigned int used;
    bool discard;
} Reader;

typedef struct {
    Mode mode;
    uint32_t baseline[MOTOR_COUNT];
    uint32_t alarms;
    uint32_t trigger_tick;
    uint32_t movement[MOTOR_COUNT];
} Guard;

Command read_command(Reader *reader, uint8_t byte);
bool guard_update(Guard *guard, Command cmd, const uint32_t counts[MOTOR_COUNT], uint32_t tick);

#endif

#include "drive.h"
#include "motor.h"
#include <string.h>

/* Columns: M1 right front, M2 right rear, M3 left front, M4 left rear.
   Positive PWM decreases counts. Forward travel increases counts on the right. */
static const struct {
    const char *name;
    int16_t pwm[MOTOR_COUNT];
} moves[] = {
    {"forward",  {-DRIVE_PWM, -DRIVE_PWM,  DRIVE_PWM,  DRIVE_PWM}},
    {"backward", { DRIVE_PWM,  DRIVE_PWM, -DRIVE_PWM, -DRIVE_PWM}},
    {"left",     {-DRIVE_PWM,  DRIVE_PWM, -DRIVE_PWM,  DRIVE_PWM}},
    {"right",    { DRIVE_PWM, -DRIVE_PWM,  DRIVE_PWM, -DRIVE_PWM}},
};

static const char *halt(Drive *d, MotorState reason, const char *reply)
{
    (void)motor_stop(reason);
    *d = (Drive){0};
    return reply;
}

const char *drive_fault(Drive *d)
{
    return halt(d, MOTOR_STOP_RX_ERROR, "ERR stopped");
}

static uint32_t elapsed_ms(uint32_t now, uint32_t start, uint32_t hz)
{
    return (uint32_t)(((uint64_t)(now - start) * 1000U) / hz);
}

const char *drive_poll(Drive *d, uint32_t now, uint32_t hz)
{
    if (d->armed && elapsed_ms(now, d->armed_at, hz) >= 1500U) {
        return halt(d, MOTOR_STOP_COMMAND, "STOP arm_timeout");
    }
    if (!d->direction) {
        return NULL;
    }
    MotorState state = motor_state();
    if (state != MOTOR_RUNNING) {
        return halt(d, state, state == MOTOR_STOP_TMR6 ? "STOP tmr6" : "ERR stopped");
    }
    if (elapsed_ms(now, d->started, hz) >= LIMIT_MS) {
        return halt(d, MOTOR_STOP_SOFTWARE_TIMEOUT, "STOP limit");
    }
    if (elapsed_ms(now, d->renewed, hz) >= WATCHDOG_MS) {
        return halt(d, MOTOR_STOP_SOFTWARE_TIMEOUT, "STOP watchdog");
    }
    return NULL;
}

const char *drive_command(Drive *d, const char *line, uint32_t now, uint32_t hz, bool still)
{
    if (strcmp(line, "stop") == 0) {
        return halt(d, MOTOR_STOP_COMMAND, "STOP command");
    }
    const char *expired = drive_poll(d, now, hz);
    if (expired) {
        return expired;
    }
    if (strcmp(line, "status") == 0) {
        return d->direction ? DRIVE_ID " running" : d->armed ? DRIVE_ID " armed" :
               still ? DRIVE_ID " idle" : DRIVE_ID " settling";
    }
    if (strcmp(line, "arm") == 0 && !d->direction && !d->armed && still) {
        d->armed = true;
        d->armed_at = now;
        return "ARMED";
    }
    for (unsigned int i = 0; i < sizeof(moves) / sizeof(moves[0]); ++i) {
        const char *name = moves[i].name;
        if (strncmp(line, "go ", 3) == 0 && strcmp(line + 3, name) == 0 &&
            d->armed && still && motor_run_group(moves[i].pwm, WATCHDOG_MS)) {
            d->armed = false;
            d->direction = name[0];
            d->started = d->renewed = now;
            return "RUN";
        }
        if (strncmp(line, "keep ", 5) == 0 && strcmp(line + 5, name) == 0 &&
            d->direction == name[0]) {
            uint32_t remaining = LIMIT_MS - elapsed_ms(now, d->started, hz);
            if (motor_renew(remaining < WATCHDOG_MS ? remaining : WATCHDOG_MS)) {
                d->renewed = now;
                return "KEEP";
            }
        }
    }
    return drive_fault(d);
}

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "drive.h"
#include "motor.h"

static MotorState state = MOTOR_STOP_COMMAND;
static int16_t last[MOTOR_COUNT];
static uint32_t window;

bool motor_run_group(const int16_t pwm[MOTOR_COUNT], uint32_t duration_ms)
{
    assert(state != MOTOR_RUNNING);
    memcpy(last, pwm, sizeof(last));
    state = MOTOR_RUNNING;
    window = duration_ms;
    return true;
}

MotorState motor_state(void) { return state; }
MotorState motor_stop(MotorState reason) { state = reason; return state; }
bool motor_renew(uint32_t remaining_ms)
{
    assert(state == MOTOR_RUNNING && remaining_ms <= WATCHDOG_MS);
    window = remaining_ms;
    return true;
}

#define EXPECT(line, ms, still, result) \
    assert(strcmp(drive_command(&d, line, ms, 1000, still), result) == 0)

int main(void)
{
    Drive d = {0};
    EXPECT("go forward", 0, true, "ERR stopped");
    EXPECT("arm", 1, false, "ERR stopped");
    EXPECT("arm", 2, true, "ARMED");
    EXPECT("go forward", 1502, true, "STOP arm_timeout");
    EXPECT("arm", 1600, true, "ARMED");
    EXPECT("go left", 1610, false, "ERR stopped");
    const char *cmd[] = {"go forward","go backward","go left","go right"};
    const char *sign[] = {"--++","++--","-+-+","+-+-"};
    for (int i = 0; i < 4; ++i) {
        EXPECT("arm", 2000, true, "ARMED");
        EXPECT(cmd[i], 2010, true, "RUN");
        assert(window == 300U);
        for (int j = 0; j < 4; ++j) {
            assert(last[j] == (sign[i][j] == '+' ? 55 : -55));
        }
        EXPECT("stop", 2020, false, "STOP command");
        assert(state != MOTOR_RUNNING);
    }
    const char *bad[] = {"go right", "keep right", "run 4 65 1000", "go forward ", "keep", "arm", ""};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        EXPECT("arm", 0, true, "ARMED");
        EXPECT("go forward", 1, true, "RUN");
        EXPECT(bad[i], 50, false, "ERR stopped");
        assert(state != MOTOR_RUNNING && !d.armed && !d.direction);
    }
    EXPECT("arm", 0, true, "ARMED");
    EXPECT("go right", 10, true, "RUN");
    EXPECT("status", 290, false, DRIVE_ID " running");
    EXPECT("keep right", 310, false, "STOP watchdog");
    EXPECT("keep right", 311, false, "ERR stopped");
    EXPECT("arm", 0, true, "ARMED");
    EXPECT("go forward", 1, true, "RUN");
    for (unsigned t = 101; t < 1001; t += 100) {
        EXPECT("keep forward", t, false, "KEEP");
    }
    assert(window == 100U);
    EXPECT("keep forward", 1001, false, "STOP limit");
    EXPECT("arm", UINT32_MAX - 120U, true, "ARMED");
    EXPECT("go left", UINT32_MAX - 99U, true, "RUN");
    EXPECT("keep left", 1, false, "KEEP");
    state = MOTOR_STOP_TMR6;
    EXPECT("keep left", 20, false, "STOP tmr6");
    assert(!d.direction);
    puts("drive tests passed");
}

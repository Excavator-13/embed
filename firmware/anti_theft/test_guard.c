#include "guard.h"
#include <assert.h>
#include <stdio.h>

static Command feed(Reader *reader, const char *line)
{
    Command cmd = NONE;
    while (*line) {
        assert(cmd == NONE);
        cmd = read_command(reader, (uint8_t)*line++);
    }
    return cmd;
}

int main(void)
{
    Reader reader = {0};
    assert(feed(&reader, "lo") == NONE);
    assert(feed(&reader, "ck\r") == LOCK);
    assert(feed(&reader, "\n") == NONE);
    assert(feed(&reader, "status\n") == STATUS);
    assert(feed(&reader, "12345678unlock\n") == INVALID);
    assert(feed(&reader, "unlock \n") == INVALID);
    assert(read_command(&reader, 0) == NONE);
    assert(feed(&reader, "unlock\n") == INVALID);
    assert(feed(&reader, "unlock\n") == UNLOCK);

    Guard g = {0};
    uint32_t counts[MOTOR_COUNT] = {0};
    for (unsigned int i = 0; i < MOTOR_COUNT; ++i) {
        counts[i] = i % 2U ? 10U : UINT32_MAX - 10U;
        uint32_t step = i % 2U ? UINT32_MAX : 1U;
        assert(!guard_update(&g, NONE, counts, 0));
        assert(guard_update(&g, LOCK, counts, 1));
        counts[i] += step * (GUARD_THRESHOLD - 1U);
        assert(!guard_update(&g, LOCK, counts, 2));
        assert(g.mode == ARMED);
        counts[i] += step;
        assert(guard_update(&g, STATUS, counts, 3));
        assert(g.mode == ALARM && g.movement[i] == GUARD_THRESHOLD);
        counts[i] = 0;
        assert(!guard_update(&g, LOCK, counts, 4));
        assert(!guard_update(&g, INVALID, counts, 5));
        assert(g.trigger_tick == 3 && g.alarms == i + 1U && g.mode == ALARM);
        assert(guard_update(&g, UNLOCK, counts, 6));
        assert(g.mode == DISARMED);
    }
    assert(guard_update(&g, LOCK, counts, 7));
    counts[0] = 20U;
    assert(!guard_update(&g, NONE, counts, 8));
    counts[0] = 0;
    assert(!guard_update(&g, NONE, counts, 9));
    counts[1] = 300U;
    counts[3] = 0U - 400U;
    assert(guard_update(&g, NONE, counts, 10));
    assert(g.movement[1] == 300 && g.movement[3] == 400 && g.alarms == 5);
    puts("guard tests passed");
}

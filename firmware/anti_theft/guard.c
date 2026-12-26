#include "guard.h"
#include <string.h>

Command read_command(Reader *reader, uint8_t byte)
{
    if (byte != '\r' && byte != '\n') {
        if (byte < 32U || byte > 126U || reader->used >= sizeof(reader->text) - 1U) {
            reader->discard = true;
        } else if (!reader->discard) {
            reader->text[reader->used++] = (char)byte;
        }
        return NONE;
    }
    reader->text[reader->used] = '\0';
    Command cmd = INVALID;
    if (!reader->discard) {
        if (reader->used == 0U) cmd = NONE;
        else if (strcmp(reader->text, "lock") == 0) cmd = LOCK;
        else if (strcmp(reader->text, "unlock") == 0) cmd = UNLOCK;
        else if (strcmp(reader->text, "status") == 0) cmd = STATUS;
    }
    reader->discard = false;
    reader->used = 0;
    return cmd;
}

/* Return true on a mode transition. Repeated lock must preserve the baseline. */
bool guard_update(Guard *guard, Command cmd, const uint32_t counts[MOTOR_COUNT], uint32_t tick)
{
    Mode before = guard->mode;
    if (cmd == UNLOCK) {
        guard->mode = DISARMED;
    } else if (before == DISARMED && cmd == LOCK) {
        memcpy(guard->baseline, counts, sizeof(guard->baseline));
        guard->mode = ARMED;
    } else if (before == ARMED) {
        for (unsigned int i = 0; i < MOTOR_COUNT; ++i) {
            /* Shorter distance modulo 2^32, including reverse travel through zero. */
            uint32_t delta = counts[i] - guard->baseline[i];
            guard->movement[i] = delta > UINT32_MAX / 2U ? 0U - delta : delta;
            if (guard->movement[i] >= GUARD_THRESHOLD) {
                guard->mode = ALARM;
            }
        }
        if (guard->mode == ALARM) {
            ++guard->alarms;
            guard->trigger_tick = tick;
        }
    }
    return before != guard->mode;
}

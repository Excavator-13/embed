#ifndef GESTURE_DRIVE_H
#define GESTURE_DRIVE_H
#include <stdbool.h>
#include <stdint.h>

#define DRIVE_ID "GESTURE4 V2.0"
#define DRIVE_PWM 55
#define WATCHDOG_MS 300U
#define LIMIT_MS 1000U

typedef struct {
    bool armed;
    char direction;
    uint32_t armed_at, started, renewed;
} Drive;

/* All timestamps in kernel ticks. The timer ISR can stop the outputs independently. */
const char *drive_poll(Drive *d, uint32_t now, uint32_t hz);
const char *drive_command(Drive *d, const char *line, uint32_t now, uint32_t hz, bool still);
const char *drive_fault(Drive *d);
#endif

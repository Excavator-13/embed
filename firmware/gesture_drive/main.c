#include "drive.h"
#include "encoder.h"
#include "motor.h"
#include "motor_serial.h"
#include "cmsis_os2.h"
#include "ohos_init.h"
#include <stdio.h>
#include <string.h>

static void reply(const char *text)
{
    serial_write(text);
    serial_write("\r\n");
}

static void drive_task(void *argument)
{
    (void)argument;
    uint32_t hz = osKernelGetTickFreq();
    if (hz == 0U || !motor_init()) {
        return;
    }
    encoder_init();
    serial_init();
    char message[120];
    (void)snprintf(message, sizeof(message), DRIVE_ID " pwm=%u watchdog_ms=%u max_ms=%u",
                   (unsigned int)DRIVE_PWM, WATCHDOG_MS, LIMIT_MS);
    reply(message);
    Drive d = {0};
    uint32_t last[MOTOR_COUNT], counts[MOTOR_COUNT];
    encoder_snapshot(last);
    uint32_t sample = osKernelGetTickCount(), quiet = sample, partial = sample;
    char line[32];
    size_t n = 0;
    bool discard = false;

    for (;;) {
        uint32_t now = osKernelGetTickCount();
        const char *event = drive_poll(&d, now, hz);
        if (event) {
            quiet = now;
            reply(event);
        }
        if (now - sample >= (hz + 4U) / 5U) {
            encoder_snapshot(counts);
            if (memcmp(last, counts, sizeof(last)) != 0 || d.direction) {
                quiet = now;
            }
            memcpy(last, counts, sizeof(last));
            sample = now;
            (void)snprintf(message, sizeof(message), "ENC %ld %ld %ld %ld",
                           (long)encoder_delta(counts[0], 0), (long)encoder_delta(counts[1], 0),
                           (long)encoder_delta(counts[2], 0), (long)encoder_delta(counts[3], 0));
            reply(message);
        }
        bool lost;
        uint8_t byte = 0;
        bool available = serial_read(&byte, &lost);
        now = osKernelGetTickCount();
        if (lost || (n && now - partial > hz / 10U)) {
            n = 0;
            discard = true;
            quiet = now;
            reply(drive_fault(&d));
        }
        if (!available) {
            (void)osDelay(1U);
            continue;
        }
        if (byte == '\n' || byte == '\r') {
            if (n && !discard) {
                line[n] = '\0';
                encoder_snapshot(counts);
                bool still = now - quiet >= (hz + 1U) / 2U &&
                             memcmp(last, counts, sizeof(last)) == 0;
                bool running = d.direction != 0;
                const char *response = drive_command(&d, line, now, hz, still);
                if (running && !d.direction) {
                    quiet = now;
                }
                reply(response);
            }
            n = 0;
            discard = false;
        } else if (!discard) {
            if (byte < 32U || byte > 126U || n >= sizeof(line) - 1U) {
                n = 0;
                discard = true;
                quiet = now;
                reply(drive_fault(&d));
            } else {
                if (n == 0U) {
                    partial = now;
                }
                line[n++] = (char)byte;
            }
        }
    }
}

static void drive_entry(void)
{
    const osThreadAttr_t attr = {
        .name = "Gesture4", .stack_size = 4096U, .priority = osPriorityNormal,
    };
    if (osThreadNew(drive_task, NULL, &attr) == NULL) {
        printf("Gesture4 task failed\r\n");
    }
}
APP_FEATURE_INIT(drive_entry);

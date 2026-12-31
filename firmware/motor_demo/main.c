#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "at32f403a_407.h"
#include "cmsis_os2.h"
#include "encoder.h"
#include "motor.h"
#include "motor_logic.h"
#include "ohos_init.h"

#include "motor_serial.h"

#define LINE_CAPACITY 48U
static MotorCalibration calibration[MOTOR_COUNT];

static long rounded_long(double value)
{
    if (value >= (double)LONG_MAX - 0.5) {
        return LONG_MAX;
    }
    if (value <= (double)LONG_MIN + 0.5) {
        return LONG_MIN;
    }
    return (long)(value + (value >= 0.0 ? 0.5 : -0.5));
}

static void report_counts(uint32_t previous[MOTOR_COUNT], uint32_t elapsed, uint32_t tick_hz)
{
    uint32_t counts[MOTOR_COUNT];
    encoder_snapshot(counts);
    for (unsigned int i = 0; i < MOTOR_COUNT; ++i) {
        int32_t total = encoder_delta(counts[i], 0);
        int32_t delta = encoder_delta(counts[i], previous[i]);
        previous[i] = counts[i];
        double cps = encoder_counts_per_second(delta, elapsed, tick_hz);
        char line[128];
        if (calibration[i].counts == 0U) {
            (void)snprintf(line, sizeof(line), "M%u count=%ld delta=%ld cps=%ld uncalibrated\r\n",
                           i + 1U, (long)total, (long)delta, rounded_long(cps));
        } else {
            double rpm = encoder_rpm(cps, calibration[i]);
            double distance = encoder_distance_mm(total, calibration[i], 100.0);
            (void)snprintf(line, sizeof(line), "M%u count=%ld delta=%ld cps=%ld rpm_milli=%ld distance_mm=%ld\r\n",
                           i + 1U, (long)total, (long)delta, rounded_long(cps),
                           rounded_long(rpm * 1000.0), rounded_long(distance));
        }
        serial_write(line);
    }
}

static void motor_task(void *argument)
{
    (void)argument;
    if (!motor_init()) {
        printf("Motor clock initialization failed\r\n");
        return;
    }
    encoder_init();
    serial_init();
    serial_write("MOTOR READY: run <wheel> <pwm> <ms> | stop | status | cal <wheel> <counts> <turns>\r\n");
    serial_write("All outputs stopped. Calibrate each wheel for this firmware.\r\n");
    char config[96];
    (void)snprintf(config, sizeof(config), "MOTOR CONFIG pwm_target_hz=%lu period_counts=%lu limit_pct=%lu max_ms=%lu\r\n",
                   (unsigned long)MOTOR_PWM_HZ, (unsigned long)MOTOR_PWM_PERIOD,
                   (unsigned long)MOTOR_RUN_LIMIT, (unsigned long)MOTOR_MAX_DURATION_MS);
    serial_write(config);

    uint32_t tick_hz = osKernelGetTickFreq();
    uint32_t period = tick_hz / 2U;
    if (period == 0U) {
        period = 1U;
    }
    uint32_t previous[MOTOR_COUNT];
    encoder_snapshot(previous);
    uint32_t last_report = osKernelGetTickCount();
    uint32_t run_start = 0;
    uint32_t run_ticks = 0;
    char line[LINE_CAPACITY];
    unsigned int length = 0;
    bool discard = false;

    for (;;) {
        uint32_t now = osKernelGetTickCount();
        if (run_ticks != 0U && (motor_state() != MOTOR_RUNNING || now - run_start >= run_ticks)) {
            MotorState stopped = motor_stop(MOTOR_STOP_SOFTWARE_TIMEOUT);
            run_ticks = 0U;
            switch (stopped) {
                case MOTOR_STOP_TMR6:
                    serial_write("MOTOR STOPPED (timed) source=tmr6\r\n");
                    break;
                case MOTOR_STOP_SOFTWARE_TIMEOUT:
                    serial_write("MOTOR STOPPED (timed) source=software_timeout\r\n");
                    break;
                case MOTOR_STOP_TX_TIMEOUT:
                    serial_write("MOTOR STOPPED (tx_timeout)\r\n");
                    break;
                default:
                    break;
            }
        }

        uint8_t byte = 0;
        bool lost;
        bool available = serial_read(&byte, &lost);

        if (lost) {
            (void)motor_stop(MOTOR_STOP_RX_ERROR);
            run_ticks = 0U;
            length = 0;
            discard = true;
            serial_write("RX error; stopped. Send newline to resync.\r\n");
        }
        bool report_requested = false;
        if (available && (byte == '\n' || byte == '\r')) {
            if (!discard && length != 0U) {
                line[length] = '\0';
                MotorCommand command;
                if (!motor_parse_command(line, &command)) {
                    serial_write("Invalid command\r\n");
                } else if (command.type == MOTOR_COMMAND_STOP) {
                    (void)motor_stop(MOTOR_STOP_COMMAND);
                    run_ticks = 0;
                    serial_write("MOTOR STOPPED (command)\r\n");
                } else if (command.type == MOTOR_COMMAND_STATUS) {
                    serial_write(motor_state() == MOTOR_RUNNING ? "MOTOR RUNNING\r\n" : "MOTOR STOPPED\r\n");
                    report_requested = true;
                } else if (motor_state() == MOTOR_RUNNING) {
                    serial_write("Motor busy; wait for stop\r\n");
                } else if (command.type == MOTOR_COMMAND_CALIBRATE) {
                    calibration[command.wheel] = (MotorCalibration){command.counts, command.turns};
                    serial_write("Calibration set\r\n");
                } else if (motor_run(command.wheel, command.pwm, command.duration_ms)) {
                    run_start = osKernelGetTickCount();
                    run_ticks = (uint32_t)(((uint64_t)command.duration_ms * tick_hz + 999U) / 1000U) + 1U;
                    char message[72];
                    (void)snprintf(message, sizeof(message), "MOTOR RUN wheel=%u pwm=%d duration_ms=%lu\r\n",
                                   (unsigned int)command.wheel + 1U, (int)command.pwm,
                                   (unsigned long)command.duration_ms);
                    serial_write(message);
                } else {
                    serial_write("Motor refused\r\n");
                }
            }
            length = 0;
            discard = false;
        } else if (available && !discard) {
            if (byte >= 32U && byte <= 126U && length < LINE_CAPACITY - 1U) {
                line[length++] = (char)byte;
            } else {
                discard = true;
                length = 0;
            }
        }

        now = osKernelGetTickCount();
        if (now - last_report >= period || (report_requested && now != last_report)) {
            report_counts(previous, now - last_report, tick_hz);
            last_report = now;
        }
        if (!available) {
            (void)osDelay(1U);
        }
    }
}

static void motor_entry(void)
{
    const osThreadAttr_t attributes = {
        .name = "Motor_Task",
        .stack_size = 4096U,
        .priority = osPriorityNormal,
    };
    if (osThreadNew(motor_task, NULL, &attributes) == NULL) {
        printf("Motor_Task create failed\r\n");
    }
}

APP_FEATURE_INIT(motor_entry);

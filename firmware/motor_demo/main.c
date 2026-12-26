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

#define SERIAL_CAPACITY 128U
#define LINE_CAPACITY 48U
#define RX_ERRORS (USART_PERR_FLAG | USART_FERR_FLAG | USART_NERR_FLAG | USART_ROERR_FLAG)

static volatile uint8_t rx_buffer[SERIAL_CAPACITY];
static volatile uint32_t rx_read, rx_write;
static volatile bool rx_lost;
static MotorCalibration calibration[MOTOR_COUNT];

void USART1_IRQHandler(void);

void USART1_IRQHandler(void)
{
    uint32_t status = USART1->sts;
    if ((status & (USART_RDBF_FLAG | RX_ERRORS)) == 0U) {
        return;
    }
    uint8_t byte = (uint8_t)usart_data_receive(USART1);
    uint32_t next = (rx_write + 1U) % SERIAL_CAPACITY;
    if ((status & RX_ERRORS) != 0U || next == rx_read) {
        rx_lost = true;
    }
    if (!rx_lost) {
        rx_buffer[rx_write] = byte;
        rx_write = next;
    }
}

static void serial_init(void)
{
    /* USART1 is the USB CH340 connection on PA9/PA10. The BSP owns USART2. */
    crm_periph_clock_enable(CRM_GPIOA_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_USART1_PERIPH_CLOCK, AT_TRUE);
    usart_reset(USART1);
    gpio_init_type pin;
    gpio_default_para_init(&pin);
    pin.gpio_pins = GPIO_PINS_9;
    pin.gpio_mode = GPIO_MODE_MUX;
    pin.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    gpio_init(GPIOA, &pin);
    pin.gpio_pins = GPIO_PINS_10;
    pin.gpio_mode = GPIO_MODE_INPUT;
    pin.gpio_pull = GPIO_PULL_UP;
    gpio_init(GPIOA, &pin);
    usart_init(USART1, 115200U, USART_DATA_8BITS, USART_STOP_1_BIT);
    usart_transmitter_enable(USART1, AT_TRUE);
    usart_receiver_enable(USART1, AT_TRUE);
    usart_interrupt_enable(USART1, USART_ERR_INT, AT_TRUE);
    usart_interrupt_enable(USART1, USART_RDBF_INT, AT_TRUE);
    NVIC_ClearPendingIRQ(USART1_IRQn);
    nvic_irq_enable(USART1_IRQn, 3, 0);
    usart_enable(USART1, AT_TRUE);
}

static void serial_write(const char *line)
{
    /* Poll only the TX register; leave interrupts enabled for the encoder
       and one-shot motor timeout. Abort output if the peripheral stalls. */
    for (; *line != '\0'; ++line) {
        uint32_t remaining = 100000U;
        while (usart_flag_get(USART1, USART_TDBE_FLAG) == RESET) {
            if (remaining-- == 0U) {
                (void)motor_stop(MOTOR_STOP_TX_TIMEOUT);
                return;
            }
        }
        usart_data_transmit(USART1, (uint16_t)(uint8_t)*line);
    }
}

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

        uint32_t mask = __get_PRIMASK();
        __disable_irq();
        bool lost = rx_lost;
        if (lost) {
            rx_read = rx_write;
            rx_lost = false;
        }
        bool available = rx_read != rx_write;
        uint8_t byte = 0;
        if (available) {
            byte = rx_buffer[rx_read];
            rx_read = (rx_read + 1U) % SERIAL_CAPACITY;
        }
        __set_PRIMASK(mask);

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

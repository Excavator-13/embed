#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "at32f403a_407.h"
#include "cmsis_os2.h"
#include "encoder.h"
#include "guard.h"
#include "bsp_led.h"
#include "ohos_init.h"

#define SERIAL_CAPACITY 128U
#define RX_ERRORS (USART_PERR_FLAG | USART_FERR_FLAG | USART_NERR_FLAG | USART_ROERR_FLAG)

static volatile uint8_t rx_buffer[SERIAL_CAPACITY];
static volatile uint32_t rx_read, rx_write;
static volatile bool rx_lost;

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
    for (; *line != '\0'; ++line) {
        uint32_t remaining = 100000U;
        while (usart_flag_get(USART1, USART_TDBE_FLAG) == RESET) {
            if (remaining-- == 0U) {
                return;
            }
        }
        usart_data_transmit(USART1, (uint16_t)(uint8_t)*line);
    }
}

static osMessageQueueId_t modes;

static void led_task(void *argument)
{
    (void)argument;
    uint32_t hz = osKernelGetTickFreq();
    Mode mode = DISARMED;
    bool on = false;
    for (;;) {
        uint32_t wait = osWaitForever;
        if (mode != DISARMED) {
            uint32_t divisor = mode == ALARM ? 10U : 2U;
            wait = (hz + divisor - 1U) / divisor;
        }
        Mode next;
        osStatus_t result = osMessageQueueGet(modes, &next, NULL, wait);
        if (result == osOK) {
            mode = next;
            on = mode != DISARMED;
        } else if (result == osErrorTimeout) {
            on = !on;
        } else {
            bsp_led_off();
            printf("Guard LED queue failed\r\n");
            return;
        }
        if (on) bsp_led_on();
        else bsp_led_off();
    }
}

static void report(const Guard *guard)
{
    static const char *const names[] = {"DISARMED", "ARMED", "ALARM"};
    static const char *const wheels[] = {"right-front", "right-rear", "left-front", "left-rear"};
    char line[100];
    (void)snprintf(line, sizeof(line), "%s alarms=%lu threshold=%u\r\n",
                   names[guard->mode], (unsigned long)guard->alarms, GUARD_THRESHOLD);
    serial_write(line);
    if (guard->mode != ALARM) return;
    for (unsigned int i = 0; i < MOTOR_COUNT; ++i) {
        if (guard->movement[i] >= GUARD_THRESHOLD) {
            (void)snprintf(line, sizeof(line), "TRIGGER M%u %s counts=%lu tick=%lu\r\n",
                           i + 1U, wheels[i], (unsigned long)guard->movement[i],
                           (unsigned long)guard->trigger_tick);
            serial_write(line);
        }
    }
}

static Command receive(Reader *reader)
{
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
        reader->discard = true;
        serial_write("RX error: send newline then retry\r\n");
    }
    return available ? read_command(reader, byte) : NONE;
}

static void monitor(void *argument)
{
    (void)argument;
    Guard guard = {0};
    Reader reader = {0};
    encoder_init();
    serial_init();
    serial_write("GUARD READY: lock | unlock | status\r\n");
    report(&guard);
    for (;;) {
        Command cmd = receive(&reader);
        uint32_t counts[MOTOR_COUNT];
        encoder_snapshot(counts);
        bool changed = guard_update(&guard, cmd, counts, osKernelGetTickCount());
        if (changed && osMessageQueuePut(modes, &guard.mode, 0, 0) != osOK) {
            serial_write("LED update failed\r\n");
        }
        if (cmd == INVALID) serial_write("Invalid command\r\n");
        if (changed || cmd != NONE) report(&guard);
        if (rx_read == rx_write) (void)osDelay(1U);
    }
}

static void guard_entry(void)
{
    const osThreadAttr_t led = {
        .name = "Guard_LED", .stack_size = 1536U, .priority = osPriorityAboveNormal,
    };
    const osThreadAttr_t watch = {
        .name = "Guard_Task", .stack_size = 4096U, .priority = osPriorityNormal,
    };
    bsp_led_init();
    modes = osMessageQueueNew(4U, sizeof(Mode), NULL);
    if (modes == NULL || osThreadNew(led_task, NULL, &led) == NULL ||
        osThreadNew(monitor, NULL, &watch) == NULL) {
        printf("Guard initialization failed\r\n");
    }
}

APP_FEATURE_INIT(guard_entry);

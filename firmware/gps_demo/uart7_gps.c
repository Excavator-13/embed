#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "at32f403a_407.h"
#include "cmsis_os2.h"
#include "gnss_rmc.h"
#include "ohos_init.h"

#ifndef GNSS_UART7_BAUD
#define GNSS_UART7_BAUD 115200U
#endif

#define RX_CAPACITY 256U
#define RX_ERRORS (USART_PERR_FLAG | USART_FERR_FLAG | USART_NERR_FLAG | USART_ROERR_FLAG)

static volatile uint8_t rx_buffer[RX_CAPACITY];
static volatile uint32_t rx_read;
static volatile uint32_t rx_write;
static volatile bool rx_lost;
static volatile uint32_t rx_bytes;
static volatile uint32_t rx_errors;
static volatile uint32_t rx_overflows;

void UART7_IRQHandler(void);

void UART7_IRQHandler(void)
{
    uint32_t status = UART7->sts;
    if ((status & (USART_RDBF_FLAG | RX_ERRORS)) == 0U) {
        return;
    }

    /* Reading status then data clears the UART receive and error flags. */
    uint8_t byte = (uint8_t)usart_data_receive(UART7);
    if ((status & USART_RDBF_FLAG) != 0U) {
        ++rx_bytes;
    }
    uint32_t next = (rx_write + 1U) % RX_CAPACITY;
    if ((status & RX_ERRORS) != 0U) {
        ++rx_errors;
        rx_lost = true;
    } else if (!rx_lost && next == rx_read) {
        ++rx_overflows;
        rx_lost = true;
    }
    if (!rx_lost) {
        rx_buffer[rx_write] = byte;
        rx_write = next;
    }
}

static void uart7_start(void)
{
    crm_periph_clock_enable(CRM_GPIOE_PERIPH_CLOCK, AT_TRUE);
    crm_periph_clock_enable(CRM_UART7_PERIPH_CLOCK, AT_TRUE);
    usart_reset(UART7);

    gpio_init_type rx_pin;
    gpio_default_para_init(&rx_pin);
    rx_pin.gpio_pins = GPIO_PINS_7;
    rx_pin.gpio_mode = GPIO_MODE_INPUT;
    rx_pin.gpio_pull = GPIO_PULL_UP;
    gpio_init(GPIOE, &rx_pin);

    usart_init(UART7, GNSS_UART7_BAUD, USART_DATA_8BITS, USART_STOP_1_BIT);
    usart_receiver_enable(UART7, AT_TRUE);
    usart_interrupt_enable(UART7, USART_ERR_INT, AT_TRUE);
    usart_interrupt_enable(UART7, USART_RDBF_INT, AT_TRUE);
    NVIC_ClearPendingIRQ(UART7_IRQn);
    nvic_irq_enable(UART7_IRQn, 2, 0);
    usart_enable(UART7, AT_TRUE);
}

static void write_log(const char *line, int length, size_t capacity)
{
    if (length < 0 || (size_t)length >= capacity) {
        return;
    }

    /* The BSP's printf masks interrupts during output. Keep UART7 IRQs enabled. */
    int32_t lock = osKernelLock();
    if (lock < 0) {
        return;
    }
    for (int index = 0; index < length; ++index) {
        fputc((unsigned char)line[index], stdout);
    }
    if (lock == 0) {
        (void)osKernelUnlock();
    }
}

static void log_fix(const GnssRmcFix *fix)
{
    char line[80];
    double latitude = fix->latitude;
    double longitude = fix->longitude;
    unsigned long lat = (unsigned long)((latitude < 0 ? -latitude : latitude) * 1000000.0 + 0.5);
    unsigned long lon = (unsigned long)((longitude < 0 ? -longitude : longitude) * 1000000.0 + 0.5);
    int length = snprintf(line, sizeof(line), "GNSS UTC=%s lat=%s%lu.%06lu lon=%s%lu.%06lu\r\n",
                          fix->utc, latitude < 0 ? "-" : "", lat / 1000000UL, lat % 1000000UL,
                          longitude < 0 ? "-" : "", lon / 1000000UL, lon % 1000000UL);
    write_log(line, length, sizeof(line));
}

static void log_reception(const uint32_t results[GNSS_RMC_FIX + 1])
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    uint32_t bytes = rx_bytes;
    uint32_t errors = rx_errors;
    uint32_t overflows = rx_overflows;
    __set_PRIMASK(mask);

    char line[160];
    int length = snprintf(line, sizeof(line),
                          "GNSS RX bytes=%lu uart_errors=%lu queue_overflows=%lu other=%lu invalid=%lu no_fix=%lu fixes=%lu\r\n",
                          (unsigned long)bytes, (unsigned long)errors, (unsigned long)overflows,
                          (unsigned long)results[GNSS_RMC_IGNORED], (unsigned long)results[GNSS_RMC_INVALID],
                          (unsigned long)results[GNSS_RMC_NO_FIX], (unsigned long)results[GNSS_RMC_FIX]);
    write_log(line, length, sizeof(line));
}

static void gps_task(void *argument)
{
    GnssRmcReader reader = {0};
    GnssRmcFix fix;
    (void)argument;

    printf("GNSS UART7 RX %lu 8N1\r\n", (unsigned long)GNSS_UART7_BAUD);
    uart7_start();
    uint32_t report_interval = osKernelGetTickFreq() * 5U;
    uint32_t last_report = osKernelGetTickCount();
    uint32_t results[GNSS_RMC_FIX + 1] = {0};
    for (;;) {
        uint32_t mask = __get_PRIMASK();
        __disable_irq();
        if (rx_lost) {
            /* Drop queued data and wait for a new '$' after a reception gap. */
            rx_read = rx_write;
            rx_lost = false;
            reader.length = 0;
        }
        bool available = rx_read != rx_write;
        uint8_t byte = 0;
        if (available) {
            byte = rx_buffer[rx_read];
            rx_read = (rx_read + 1U) % RX_CAPACITY;
        }
        __set_PRIMASK(mask);

        if (!available) {
            (void)osDelay(1);
        } else {
            GnssRmcResult result = gnss_rmc_feed(&reader, byte, &fix);
            if (result != GNSS_RMC_PENDING) {
                ++results[result];
                if (result == GNSS_RMC_FIX) {
                    log_fix(&fix);
                }
            }
        }
        uint32_t now = osKernelGetTickCount();
        if (now - last_report >= report_interval) {
            last_report = now;
            log_reception(results);
        }
    }
}

static void gps_entry(void)
{
    const osThreadAttr_t attributes = {
        .name = "GPS_Task",
        .stack_size = 2048U,
        .priority = osPriorityNormal,
    };

    if (osThreadNew(gps_task, NULL, &attributes) == NULL) {
        printf("GPS_Task create failed\r\n");
    }
}

APP_FEATURE_INIT(gps_entry);

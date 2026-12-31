#include "motor_serial.h"
#include "motor.h"
#include "at32f403a_407.h"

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

void serial_init(void)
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

void serial_write(const char *line)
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

bool serial_read(uint8_t *byte, bool *lost)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    *lost = rx_lost;
    if (*lost) {
        rx_read = rx_write;
        rx_lost = false;
    }
    bool available = rx_read != rx_write;
    if (available) {
        *byte = rx_buffer[rx_read];
        rx_read = (rx_read + 1U) % SERIAL_CAPACITY;
    }
    __set_PRIMASK(mask);
    return available;
}

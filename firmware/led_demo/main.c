#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "bsp_led.h"
#include "cmsis_os2.h"
#include "ohos_init.h"

static void LedTask(void *argument)
{
    uint32_t tick_hz = osKernelGetTickFreq();
    uint32_t half_second_ticks = tick_hz / 2U + tick_hz % 2U;

    (void)argument;
    if (half_second_ticks == 0U) {
        printf("LED: invalid kernel tick frequency\n");
        osThreadExit();
        return;
    }

    for (;;) {
        bsp_led_on();
        printf("led on\n");
        if (osDelay(half_second_ticks) != osOK) {
            break;
        }
        bsp_led_off();
        printf("led off\n");
        if (osDelay(half_second_ticks) != osOK) {
            break;
        }
    }
    bsp_led_off();
    printf("LED: delay failed; task stopped\n");
    osThreadExit();
}

static void MainEntry(void)
{
    const osThreadAttr_t attributes = {
        .name = "LED_Task",
        .stack_size = 1024U,
        .priority = osPriorityNormal,
    };

    printf("HelloWorld\r\n");
    bsp_led_init();
    if (osThreadNew(LedTask, NULL, &attributes) == NULL) {
        printf("LED_Task create failed\n");
    }
}

APP_FEATURE_INIT(MainEntry);

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "cmsis_os2.h"
#include "ohos_init.h"

typedef struct {
    osMutexId_t mutex;
    osSemaphoreId_t start;
    osMessageQueueId_t results;
    osThreadId_t worker;
    uint32_t timeout;
    uint32_t counter;
} Demo;

static bool demonstrate_delays(uint32_t ticks)
{
    uint32_t start = osKernelGetTickCount();
    osStatus_t relative = osDelay(ticks);
    uint32_t elapsed = osKernelGetTickCount() - start;

    start = osKernelGetTickCount();
    osStatus_t absolute = osDelayUntil(start + ticks);
    uint32_t waited = osKernelGetTickCount() - start;
    printf("RTOS delay relative=%lu absolute=%lu requested=%lu ticks\r\n",
           (unsigned long)elapsed, (unsigned long)waited, (unsigned long)ticks);
    return relative == osOK && absolute == osOK && elapsed >= ticks && waited >= ticks;
}

static void worker(void *argument)
{
    Demo *demo = argument;
    if (osSemaphoreAcquire(demo->start, demo->timeout) != osOK) {
        return;
    }
    printf("RTOS semaphore woke worker\r\n");

    osStatus_t result = osMutexAcquire(demo->mutex, 0);
    if (result == osOK) {
        (void)osMutexRelease(demo->mutex);
    }
    if (osMessageQueuePut(demo->results, &result, 0, demo->timeout) != osOK) {
        return;
    }

    result = osMutexAcquire(demo->mutex, demo->timeout);
    if (result == osOK) {
        ++demo->counter;
        result = osMutexRelease(demo->mutex);
    }
    (void)osMessageQueuePut(demo->results, &result, 0, demo->timeout);
}

static bool run_worker(Demo *demo)
{
    const osThreadAttr_t attr = {
        .name = "RTOS_Worker",
        .attr_bits = osThreadJoinable,
        .stack_size = 2048U,
        .priority = osPriorityAboveNormal,
    };
    if (osSemaphoreAcquire(demo->start, 0) != osErrorResource ||
        osMutexAcquire(demo->mutex, 0) != osOK) {
        return false;
    }

    demo->worker = osThreadNew(worker, demo, &attr);
    if (demo->worker == NULL) {
        (void)osMutexRelease(demo->mutex);
        return false;
    }
    printf("RTOS thread created\r\n");
    ++demo->counter;

    /* Hold the mutex until the worker reports its nonblocking attempt. */
    osStatus_t busy = osError;
    bool received = osSemaphoreRelease(demo->start) == osOK &&
                    osMessageQueueGet(demo->results, &busy, NULL, demo->timeout) == osOK;
    osStatus_t unlocked = osMutexRelease(demo->mutex);

    osStatus_t acquired = osError;
    bool finished = received &&
                    osMessageQueueGet(demo->results, &acquired, NULL, demo->timeout) == osOK;
    if (osThreadJoin(demo->worker) != osOK) {
        /* Keep the context and its objects alive if the worker cannot be joined. */
        printf("RTOS FAIL worker join\r\n");
        return false;
    }
    demo->worker = NULL;

    printf("RTOS queue busy=%d acquired=%d counter=%lu\r\n",
           (int)busy, (int)acquired, (unsigned long)demo->counter);
    return finished && busy == osErrorResource && unlocked == osOK &&
           acquired == osOK && demo->counter == 2U;
}

static void rtos_task(void *argument)
{
    (void)argument;
    uint32_t frequency = osKernelGetTickFreq();
    if (frequency == 0U || !demonstrate_delays(frequency / 10U + (frequency % 10U != 0U))) {
        printf("RTOS FAIL delay\r\n");
        return;
    }

    static Demo demo;
    demo.timeout = frequency;
    demo.mutex = osMutexNew(NULL);
    demo.start = osSemaphoreNew(1, 0, NULL);
    demo.results = osMessageQueueNew(2, sizeof(osStatus_t), NULL);

    bool passed = demo.mutex != NULL && demo.start != NULL && demo.results != NULL &&
                  run_worker(&demo);
    if (demo.worker == NULL) {
        if (demo.results != NULL) {
            passed = (osMessageQueueDelete(demo.results) == osOK) && passed;
        }
        if (demo.start != NULL) {
            passed = (osSemaphoreDelete(demo.start) == osOK) && passed;
        }
        if (demo.mutex != NULL) {
            passed = (osMutexDelete(demo.mutex) == osOK) && passed;
        }
    }
    printf("RTOS %s\r\n", passed ? "PASS" : "FAIL synchronization");
}

static void rtos_entry(void)
{
    const osThreadAttr_t attr = {
        .name = "RTOS_Demo",
        .stack_size = 2048U,
        .priority = osPriorityNormal,
    };
    if (osThreadNew(rtos_task, NULL, &attr) == NULL) {
        printf("RTOS FAIL demo thread\r\n");
    }
}

APP_FEATURE_INIT(rtos_entry);

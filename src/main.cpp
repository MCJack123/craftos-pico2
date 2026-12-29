#include <FreeRTOS.h>
#include <task.h>
#include <pico/platform.h>
#include <pico/aon_timer.h>
#include <pico/stdio.h>
#include <hardware/gpio.h>
#include <hardware/exception.h>
#include <sfe_pico_alloc.h>
#include <craftos.h>
#include "drivers/screen.hpp"
#include "drivers/hid.hpp"
#include "drivers/usb-pio.hpp"
#include "modules/terminal.hpp"

extern "C" void fs_init(void);
extern void machine_main(void*);
extern "C" const craftos_func_t F_func;
extern void peripheral_detect_init(void);

TaskHandle_t mainTask;

extern "C" {
    void vApplicationStackOverflowHook( TaskHandle_t xTask,
                                        char * pcTaskName )
    {
        /* Check pcTaskName for the name of the offending task,
         * or pxCurrentTCB if pcTaskName has itself been corrupted. */
        panic("stack overflow for task %s", pcTaskName);
    }

    void __not_in_flash_func(hardfault_handler)(void) {
        panic("hard fault");
    }
}

void vPrintDetailedHeapStats(void) {
    HeapStats_t xHeapStats;
    vPortGetHeapStats(&xHeapStats);

    printf("Available Heap: %u bytes\n", (unsigned int)xHeapStats.xAvailableHeapSpaceInBytes);
    printf("Largest Free Block: %u bytes\n", (unsigned int)xHeapStats.xSizeOfLargestFreeBlockInBytes);
    printf("Smallest Free Block: %u bytes\n", (unsigned int)xHeapStats.xSizeOfSmallestFreeBlockInBytes);
    printf("Free Blocks Count: %u\n", (unsigned int)xHeapStats.xNumberOfFreeBlocks);
    printf("Min Ever Free: %u bytes\n", (unsigned int)xHeapStats.xMinimumEverFreeBytesRemaining);
    printf("Total Allocations: %u | Total Frees: %u\n",
           (unsigned int)xHeapStats.xNumberOfSuccessfulAllocations,
           (unsigned int)xHeapStats.xNumberOfSuccessfulFrees);
}

void app_main(void* arg) {
    vTaskCoreAffinitySet(xTaskGetIdleTaskHandleForCore(0), 1);
    stdio_init_all();
    gpio_set_function(8, GPIO_FUNC_UART);
    gpio_set_function(9, GPIO_FUNC_UART);
    craftos_init(&F_func);
    fs_init();
    screen_init();
    terminal_init();
    usb_pio_init();
    hid_init();
    peripheral_detect_init();
    vPrintDetailedHeapStats();
    timespec now;
    now.tv_nsec = 0;
    now.tv_sec = 1790812800; // 2026-10-01T00:00:00Z
    aon_timer_start(&now);
    settimeofday((timeval*)&now, NULL);
    machine_main(arg);
}

int main(void) {
    exception_set_exclusive_handler(HARDFAULT_EXCEPTION, hardfault_handler);
    xTaskCreateAffinitySet(app_main, "main", 16384, NULL, 1, 1, &mainTask);
    vTaskStartScheduler();
    return 0;
}
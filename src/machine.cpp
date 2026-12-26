#include <string.h>
extern "C" {
#include <sfe_psram.h>
#include <lua.h>
}
#include <FreeRTOS.h>
#include <task.h>
#include "event.hpp"
#include "drivers/screen.hpp"
#include <craftos.h>
#include <fcntl.h>
#include <hardware/flash.h>
#include <pico/bootrom.h>
#include <boot/picoboot_constants.h>
#include <sfe_pico_alloc.h>
#include <cyw43_ll.h>

extern "C" {
    extern const unsigned char craftos2_rom[];
    craftos_machine_t machine = NULL;
}

static bool forceLocalAlloc = false;

static void *l_alloc (void *ud, void *ptr, size_t osize, size_t nsize) {
  (void)ud; (void)osize;  /* not used */
  if (nsize == 0) {
    if (((ptrdiff_t)ptr & 0xFF000000) == 0x11000000)
        sfe_mem_free(ptr);
    else
        free(ptr);
    return NULL;
  }
  if (osize == 0) {
    return sfe_mem_malloc(nsize);
  }
  else if ((ptr == NULL && forceLocalAlloc) || (ptr != NULL && ((ptrdiff_t)ptr & 0xFF000000) != 0x11000000))
    return realloc(ptr, nsize);
  else
    return sfe_mem_realloc(ptr, nsize);
}

void machine_main(void*) {
    if (!sfe_pico_alloc_init()) forceLocalAlloc = true;

    craftos_machine_config_t config = {
        0,
        NULL, /* TODO: label */
        craftos2_rom,
        NULL,
        320,
        240,
        1,
        "C:/",
        "bios.use_multishell=false,shell.autocomplete=false",
        l_alloc,
        NULL
    };
    machine = craftos_machine_create(&config);
    craftos_status_t status;
    do {
        status = craftos_machine_run(machine);
        if (status == CRAFTOS_MACHINE_STATUS_YIELD) {
            event_pull(machine);
        } else if (status == CRAFTOS_MACHINE_STATUS_RESTART) {
            screen_deinit();
            rom_reboot(REBOOT2_FLAG_REBOOT_TYPE_NORMAL, 0, 0, 0);
            vTaskDelay(portMAX_DELAY);
        } else if (status == CRAFTOS_MACHINE_STATUS_SHUTDOWN) {
            screen_deinit();
            panic("shutdown");
        } else if (status == CRAFTOS_MACHINE_STATUS_ERROR) {
            while (1);
            panic("error");
        }
    } while (status == CRAFTOS_MACHINE_STATUS_YIELD);
    printf("Closing session.\n");
    //craftos_terminal_clear(machine->term, -1, 0xFE);
    craftos_terminal_write_literal(machine->term, 0, 0, "Error running computer", 0xFE);
    craftos_terminal_write_literal(machine->term, 0, 1, "ComputerCraft may be installed incorrectly", 0xFE);
    //craftos_machine_destroy(machine);
    //machine = NULL;
    while (true) vTaskDelay(pdMS_TO_TICKS(1000));
}

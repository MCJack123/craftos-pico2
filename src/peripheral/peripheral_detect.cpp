#include <FreeRTOS.h>
#include <task.h>
#include <semphr.h>
#include <hardware/irq.h>
#include <hardware/pio.h>
#include <hardware/clocks.h>
#include <pico/time.h>
#include <craftos.h>
#include "../event.hpp"
#include "peripheral.hpp"
#include "../drivers/1wire.h"
#include <board/defs.h>

extern "C" {
    extern craftos_machine_t machine;
}

#ifdef CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC
#if CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC == 1
extern int drive_get_det();
#endif
#endif

static SemaphoreHandle_t onewire_lock;
static OW onewire_inst[2];
static TaskHandle_t detect_task;
static struct peripheral * peripherals[8] = {
    NULL,
    &peripheral_drive,
    &peripheral_speaker,
    &peripheral_modem,
    NULL,
    NULL,
    NULL,
    NULL
};

int peripheral_detect_query(bool right, uint8_t cmd) {
#ifdef CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC
    if (!right) {
        switch (cmd) {
            case PERIPHERAL_CMD_GET_TYPE: return CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC;
            case PERIPHERAL_CMD_GET_PORT: return CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC_PORT;
            default: return 0;
        }
    }
#endif
#ifdef CRAFTOS_PICO2_PERIPHERAL_RIGHT_STATIC
    if (right) {
        switch (cmd) {
            case PERIPHERAL_CMD_GET_TYPE: return CRAFTOS_PICO2_PERIPHERAL_RIGHT_STATIC;
            case PERIPHERAL_CMD_GET_PORT: return CRAFTOS_PICO2_PERIPHERAL_RIGHT_STATIC_PORT;
            default: return 0;
        }
    }
#endif
#if defined(CRAFTOS_PICO2_PERIPHERAL_RIGHT_SOCKET) || defined(CRAFTOS_PICO2_PERIPHERAL_LEFT_SOCKET)
    int retval = -1;
    OW *ow_inst = &onewire_inst[right ? 1 : 0];
    xSemaphoreTake(onewire_lock, portMAX_DELAY);
    if (ow_reset(ow_inst)) {
        ow_send(ow_inst, cmd);
        retval = ow_read(ow_inst);
    }
    xSemaphoreGive(onewire_lock);
    return retval;
#else
    return 0;
#endif
}

static void peripheral_detect_task(void* unused) {
#if defined(CRAFTOS_PICO2_PERIPHERAL_RIGHT_SOCKET) || defined(CRAFTOS_PICO2_PERIPHERAL_LEFT_SOCKET)
    // Choose PIO instance (0 or 1)
    PIO pio = pio2;

    // Add PIO program to PIO instruction memory. SDK will find location and
    // return with the memory offset of the program.
    uint offset = pio_add_program(pio, &onewire_program);

#ifdef CRAFTOS_PICO2_PERIPHERAL_LEFT_SOCKET
    ow_init(&onewire_inst[0], pio, offset, CRAFTOS_PICO2_PERIPHERAL_LEFT_PIN_DET);
#endif
#ifdef CRAFTOS_PICO2_PERIPHERAL_RIGHT_SOCKET
    ow_init(&onewire_inst[1], pio, offset, CRAFTOS_PICO2_PERIPHERAL_RIGHT_PIN_DET);
#endif
#endif
    while (machine == NULL) vTaskDelay(1);

    int last_id[2] = {-1, -1};
    void* userp[3] = {NULL, NULL, NULL};
#if defined(CRAFTOS_PICO2_PERIPHERAL_RIGHT_SOCKET) || defined(CRAFTOS_PICO2_PERIPHERAL_LEFT_SOCKET)
    while (true) {
        for (int isRight = 0; isRight < 2; isRight++) {
            int id = peripheral_detect_query(isRight, PERIPHERAL_CMD_GET_TYPE);
            for (int i = 0; i < 5; i++) if (peripheral_detect_query(isRight, PERIPHERAL_CMD_GET_TYPE) != id) goto skip;
            if (id != -1) {
                if (last_id[isRight] != -1 && last_id[isRight] != id && peripherals[last_id[isRight]] != NULL && userp[isRight] != NULL) {
                    peripherals[last_id[isRight]]->close(userp[isRight]);
                    event_t event;
                    event.type = EVENT_TYPE_PERIPHERAL_DETACH;
                    event.peripheral.side = isRight ? "right" : "left";
                    event_push(&event);
                    craftos_machine_peripheral_detach(machine, isRight ? "right" : "left");
                    last_id[isRight] = -1;
                }
                if (last_id[isRight] == -1 && id < 8) {
                    if (peripherals[id] != NULL) {
                        if (peripherals[id]->open(isRight, &userp[isRight]) == 0) {
                            event_t event;
                            event.type = EVENT_TYPE_PERIPHERAL;
                            event.peripheral.side = isRight ? "right" : "left";
                            event_push(&event);
                            craftos_machine_peripheral_attach(machine, isRight ? "right" : "left", peripherals[id]->types, peripherals[id]->funcs, userp[isRight]);
                        }
                    }
                    last_id[isRight] = id;
                }
            } else if (last_id[isRight] != -1 && peripherals[last_id[isRight]] != NULL) {
                peripherals[last_id[isRight]]->close(userp[isRight]);
                event_t event;
                event.type = EVENT_TYPE_PERIPHERAL_DETACH;
                event.peripheral.side = isRight ? "right" : "left";
                event_push(&event);
                craftos_machine_peripheral_detach(machine, isRight ? "right" : "left");
                last_id[isRight] = -1;
            }
            skip: (void)0;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
#endif

#ifdef CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC
    {
        if (peripherals[CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC]->open(false, &userp[false]) == 0) {
            event_t event;
            event.type = EVENT_TYPE_PERIPHERAL;
            event.peripheral.side = "left";
            event_push(&event);
            craftos_machine_peripheral_attach(machine, "left", peripherals[CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC]->types, peripherals[CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC]->funcs, userp[false]);
        }
    }
#endif

#ifdef CRAFTOS_PICO2_PERIPHERAL_RIGHT_STATIC
    {
        if (peripherals[CRAFTOS_PICO2_PERIPHERAL_RIGHT_STATIC]->open(true, &userp[true]) == 0) {
            event_t event;
            event.type = EVENT_TYPE_PERIPHERAL;
            event.peripheral.side = "right";
            event_push(&event);
            craftos_machine_peripheral_attach(machine, "right", peripherals[CRAFTOS_PICO2_PERIPHERAL_RIGHT_STATIC]->types, peripherals[CRAFTOS_PICO2_PERIPHERAL_RIGHT_STATIC]->funcs, userp[true]);
        }
    }
#endif

#ifdef CRAFTOS_PICO2_PERIPHERAL_TOP_STATIC
    {
        if (peripherals[CRAFTOS_PICO2_PERIPHERAL_TOP_STATIC]->open(true, &userp[2]) == 0) {
            event_t event;
            event.type = EVENT_TYPE_PERIPHERAL;
            event.peripheral.side = "top";
            event_push(&event);
            craftos_machine_peripheral_attach(machine, "top", peripherals[CRAFTOS_PICO2_PERIPHERAL_TOP_STATIC]->types, peripherals[CRAFTOS_PICO2_PERIPHERAL_TOP_STATIC]->funcs, userp[2]);
        }
    }
#endif

    vTaskDelete(NULL);
}

void peripheral_detect_init() {
#if defined(CRAFTOS_PICO2_PERIPHERAL_RIGHT_SOCKET) || defined(CRAFTOS_PICO2_PERIPHERAL_LEFT_SOCKET)
#ifdef CRAFTOS_PICO2_PERIPHERAL_RIGHT_SOCKET
    gpio_set_function(CRAFTOS_PICO2_PERIPHERAL_RIGHT_PIN_CS, GPIO_FUNC_NULL);
    gpio_set_function(CRAFTOS_PICO2_PERIPHERAL_RIGHT_PIN_SCK, GPIO_FUNC_NULL);
    gpio_set_function(CRAFTOS_PICO2_PERIPHERAL_RIGHT_PIN_MOSI, GPIO_FUNC_NULL);
    gpio_set_function(CRAFTOS_PICO2_PERIPHERAL_RIGHT_PIN_MISO, GPIO_FUNC_NULL);
#endif
#ifdef CRAFTOS_PICO2_PERIPHERAL_LEFT_SOCKET
    gpio_set_function(CRAFTOS_PICO2_PERIPHERAL_LEFT_PIN_CS, GPIO_FUNC_NULL);
    gpio_set_function(CRAFTOS_PICO2_PERIPHERAL_LEFT_PIN_SCK, GPIO_FUNC_NULL);
    gpio_set_function(CRAFTOS_PICO2_PERIPHERAL_LEFT_PIN_MOSI, GPIO_FUNC_NULL);
    gpio_set_function(CRAFTOS_PICO2_PERIPHERAL_LEFT_PIN_MISO, GPIO_FUNC_NULL);
#endif
    onewire_lock = xSemaphoreCreateMutex();
    vQueueAddToRegistry(onewire_lock, "onewire_lock");
#endif
    xTaskCreate(peripheral_detect_task, "peripheral_detect", 1536, NULL, 4, &detect_task);
}

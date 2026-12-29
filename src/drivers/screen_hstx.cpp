#include <board/defs.h>
#ifdef CRAFTOS_PICO2_SCREEN_HSTX

#include <Adafruit_dvhstx.h>
#include <hardware/vreg.h>
#include <FreeRTOS.h>
#include <task.h>

static uint16_t _framebuffer[320 * 240];
uint16_t * framebuffer = _framebuffer;
DVHSTX16 display(ADAFRUIT_FRUIT_JAM_CFG, DVHSTX_RESOLUTION_320x240, false, framebuffer);
uint32_t rgbLEDColor = 0x004000;

void _screen_init(void*) {
    display.begin();
    vTaskDelete(NULL);
}

int screen_init(void) {
    vreg_set_voltage(VREG_VOLTAGE_1_30); // bump voltage since HSTX OC's to 240 MHz
    xTaskCreateAffinitySet(_screen_init, "screen init", 2048, NULL, configMAX_PRIORITIES-1, 2, NULL);
    return 0;
}

void screen_update(void) {
    
}

void screen_deinit(void) {
    display.end(); // TODO: this will crash when it tries to deallocate the framebuffer
}

#endif
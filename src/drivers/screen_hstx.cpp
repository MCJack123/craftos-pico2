#include <board/defs.h>
#ifdef CRAFTOS_PICO2_SCREEN_HSTX

#include <Adafruit_dvhstx.h>
#include <hardware/vreg.h>

DVHSTX16 display(ADAFRUIT_FRUIT_JAM_CFG, DVHSTX_RESOLUTION_320x240);
uint16_t * framebuffer;
uint32_t rgbLEDColor = 0x004000;

int screen_init(void) {
    vreg_set_voltage(VREG_VOLTAGE_1_30); // bump voltage since HSTX OC's to 240 MHz
    display.begin();
    framebuffer = display.getBuffer();
    return 0;
}

void screen_update(void) {
    
}

void screen_deinit(void) {
    display.end();
}

#endif
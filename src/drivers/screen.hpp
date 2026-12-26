#ifndef SCREEN_H
#define SCREEN_H
#include <stdint.h>

#define FB_WIDTH    320
#define FB_HEIGHT   240
#define FB_UWIDTH   320
#define FB_UHEIGHT  240
#define FB_PTR (framebuffer + FB_WIDTH * ((FB_HEIGHT % 9) / 2) + ((FB_WIDTH % 6) / 2))

extern uint16_t * framebuffer;
extern uint32_t rgbLEDColor;

extern int screen_init(void);
extern void screen_update(void);
extern void screen_deinit(void);

#endif

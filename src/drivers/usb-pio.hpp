#include <board/defs.h>
#ifdef CRAFTOS_PICO2_USB_PIO

extern void usb_pio_init();

#else
#define usb_pio_init() (void)0
#endif
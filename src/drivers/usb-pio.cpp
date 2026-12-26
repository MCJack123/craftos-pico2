#include <board/defs.h>
#ifdef CRAFTOS_PICO2_USB_PIO

#include <pio_usb.h>
#include <tusb.h>
#include <hardware/gpio.h>

void usb_pio_init() {
    gpio_init(CRAFTOS_PICO2_USB_PIO_PIN_5V);
    gpio_set_dir(CRAFTOS_PICO2_USB_PIO_PIN_5V, true);
    gpio_put(CRAFTOS_PICO2_USB_PIO_PIN_5V, false);
    busy_wait_us(500);
    gpio_put(CRAFTOS_PICO2_USB_PIO_PIN_5V, true);
    pio_usb_configuration_t config = PIO_USB_DEFAULT_CONFIG;
    config.pin_dp = CRAFTOS_PICO2_USB_PIO_PIN_DP;
    config.tx_ch = 5;
    config.pio_rx_num = 1;
    tuh_configure(BOARD_TUH_RHPORT, TUH_CFGID_RPI_PIO_USB_CONFIGURATION, &config);
}

#endif
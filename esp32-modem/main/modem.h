#ifndef ESP32_MODEM_MODEM_H
#define ESP32_MODEM_MODEM_H

#include <stdint.h>

extern int modem_open(uint16_t channel);
extern int modem_isOpen(uint16_t channel);
extern int modem_close(uint16_t channel);
extern void modem_closeAll();
extern int modem_transmit(uint16_t channel, uint16_t replyChannel, uint8_t* enc, size_t len);

#endif
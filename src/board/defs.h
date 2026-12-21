#include <pico.h>
#if defined(PIMORONI_PICO_PLUS2_RP2350) || defined(PIMORONI_PICO_PLUS2_W_RP2350) || defined(PIMORONI_PICO_LIPO2) || defined(PIMORONI_PICO_LIPO2XL_W)
#include "picoplus2.h"
#elif defined(ADAFRUIT_FRUIT_JAM)
#include "fruitjam.h"
#else
#error Unknown board type, please set the feature support definitions manually
#endif

# craftos-pico2
A ComputerCraft emulator and operating system for Pi Pico 2, plus peripherals.

![image](images/computer.jpg)

## Hardware
The [Adafruit Fruit Jam](https://www.adafruit.com/product/6200) board has all of the hardware together in a single package and is recommended for basic users - simply program it, plug in an HDMI monitor and USB keyboard and go. The Fruit Jam does not support external peripherals, but it comes with three built-in peripherals: drive (SD card slot), speaker (headphone out & on-board speaker), and modem/Wi-Fi (ESP32-C6 coprocessor).

For advanced users, you may assemble your own solution based off a standalone RP2350-based board:

### Core
- Any RP2350-based board with:
  - On-board PSRAM - 2 MB minimum, 8 MB recommended
  - At least 4 MB of flash - the OS is on a 2 MB partition, and any extra space is available for user storage
  - Pimoroni Pico Plus 2 (W/LiPo) recommended as the I/O is designed around this board.
  - If you use a different board setup, add a header to the `src/board` folder with pin and peripheral assignments.
- Pimoroni Pico Display 2.8", or any ST7789-based 320x240 LCD on the same pins
- USB-C to USB-A adapter and keyboard
- Chopped up USB cable or port to provide 5V power

To be able to use USB devices (keyboard) you will need to power the board separately. Since the Pico Display is a backpack form factor, you can wrap the ends of wires around the VBUS and GND pins each while the Pico is pulled out a little, and then afterward fully seat the Pico in the socket. Then connect the wires to any 5V source. (If you're using the LiPo board then you shouldn't have to worry about this unless you want a separate charging port.)

### Peripherals
Peripherals communicate through the SP/CE ports on the Pico Plus 2 (GPIO 32-36) and the Pico Display 2.8" (GPIO 7-11). The usage of the pins varies depending on the peripheral type.

#### Peripheral ID
The BL pin on the connector (GPIO 7/36) is used for peripheral identification. This carries the 1-Wire protocol using a simple command-response system: the computer issues a reset, and then a 1 byte command; the peripheral then sends back a 1 byte response. The following commands are currently implemented:

- 0x01: Reply with the peripheral type ID.
- 0x02: Reply with the current GPIO input state. (Used for GPIO expansion, necessary for some peripherals)

The peripheral ID code in `Peripheral1Wire.X` is designed for PIC chips (currently targeting PIC16LF1613 but the code is portable to any 16 MHz-capable PIC), but any microcontroller that can operate as a 1-Wire device can be used. For example, the monitor's ESP32-S3 driver handles 1-Wire itself in parallel with the display code. Assume all peripherals require one of these chips unless otherwise specified.

#### Drive (ID 1)
- (micro)SD card slot breakout with SPI pinout
- For light: Green LED and 60Ω resistor, and a breakout with a detection switch

#### Speaker (ID 2)
- Audio amplifier (PAM8302 recommended)
- Speaker cone
- For PWM filtering: 10kΩ resistor and 680 pF capacitor

#### Modem (ID 3)
- RM2 modem (Pimoroni breakout with SP/CE recommended)

#### Monitor (ID 4)
- Adafruit Qualia ESP32-S3
- TL040HDS20(CT) display (720x720 4" RGB666 TTL display, optionally with capacitive touch)
- 3-pin JST PH connector required for non-USB power
- External microcontroller not required

#### Printer (ID 5)
- ESC/POS-compatible receipt printer with RS-232 interface
- RS-232 to TTL UART level shifter supporting 3.3V logic levels (MAX3232 or MAX3243 recommended)

![peripheral wiring](images/peripherals1.png)

![peripheral wiring](images/peripherals2.png)

### Cases
Model files for 3D printing are in `models` in FreeCAD format, which can be exported to STL/STEP for printing. Different colored sections are different bodies, so make sure to export each body individually and then combine them with different colors when printing.

## License
MIT

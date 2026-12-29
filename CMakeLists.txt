# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD adafruit_fruit_jam CACHE STRING "Board type")
set(PICO_CYW43_SUPPORTED ON)
set(PICO_PIO_USB_PATH "${CMAKE_SOURCE_DIR}/vendor/Pico-PIO-USB")

cmake_minimum_required(VERSION 3.12)

# Pull in PICO SDK (must be before project)
include(pico_sdk_import.cmake)

# We also need PICO EXTRAS
include(pico_extras_import.cmake)

# We also need Pimoroni
include(pimoroni_pico_import.cmake)

set(FREERTOS_KERNEL_PATH "${CMAKE_SOURCE_DIR}/vendor/FreeRTOS-Kernel")
include(FreeRTOS_Kernel_import.cmake)

project(craftos-pico2 C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -DPICO_MALLOC_PANIC=0 -DPICO_MAX_SHARED_IRQ_HANDLERS=8 -DCYW43_CONFIG_FILE='<cyw43_config_craftos.h>' -DHTTP_WEBSOCK=1 -DCFG_OS_FREERTOS=1 -DSFE_RP2350_XIP_CSI_PIN=47 -DPICO_AUDIO_I2S_PIO=2")
set(CMAKE_ASM_FLAGS "${CMAKE_ASM_FLAGS} -DPICO_MAX_SHARED_IRQ_HANDLERS=8")
set(CMAKE_C_FLAGS_DEBUG "-g -O0")

# Initialize the Pico SDK
pico_sdk_init()

include_directories(craftos2-pico
    src
    vendor/sparkfun-pico/sparkfun_pico
    vendor/littlefs
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/include/
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/include/ 
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/portable/RP2040/
)
add_executable(craftos-pico2
    src/modules/terminal.cpp src/modules/fs.c src/modules/fs_lfs.c src/modules/fs_fat.c src/modules/http_esp32c6.cpp
    src/drivers/hid.cpp src/drivers/screen_st7789.cpp src/drivers/screen_hstx.cpp src/drivers/audio.c src/drivers/1wire.c src/drivers/usb-pio.cpp src/drivers/tlv320dac3100.c
    src/peripheral/peripheral_detect.cpp
    src/peripheral/drive.cpp src/peripheral/speaker.cpp src/peripheral/modem_cyw43.cpp src/peripheral/modem_esp32c6.cpp
    src/machine.cpp src/event.cpp src/funcs.cpp
    src/craftos2_rom.c
    src/main.cpp

    vendor/littlefs/lfs.c vendor/littlefs/lfs_util.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_crc.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_dir.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_error.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_fat.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_file.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_format.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_ioman.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_locking.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_memory.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_stdio.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_string.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_sys.c
    vendor/freertos-fat/src/Lab-Project-FreeRTOS-FAT/ff_time.c 
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/portable/RP2040/dma_interrupts.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/portable/RP2040/ff_sddisk.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/portable/RP2040/sd_card.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/portable/RP2040/SPI/sd_card_spi.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/portable/RP2040/SPI/sd_spi.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/portable/RP2040/SPI/my_spi.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/portable/RP2040/SDIO/sd_card_sdio.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/portable/RP2040/SDIO/rp2040_sdio.c
    #vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/crash.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/crc.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/ff_utils.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/file_stream.c
    #vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/freertos_callbacks.c
    #vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/FreeRTOS_strerror.c
    #vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/FreeRTOS_time.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/my_debug.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/sd_timeouts.c
    vendor/freertos-fat/src/FreeRTOS+FAT+CLI/src/util.c
)
pico_generate_pio_header(craftos-pico2 ${CMAKE_CURRENT_LIST_DIR}/src/drivers/1wire.pio)

include(common/pimoroni_i2c)
include(common/pimoroni_bus)
include(drivers/rgbled/rgbled)
add_subdirectory(vendor/sparkfun-pico/sparkfun_pico)
add_subdirectory(vendor/craftos-base)
#add_subdirectory(vendor/qoraal-http)

if(PICO_BOARD MATCHES adafruit_fruit_jam)
    message(STATUS "Building for Adafruit Fruit Jam")

    set(MY_LIBRARIES arduino-compat pac-adafruit-dvi-hstx pico_pio_usb tinyusb_pico_pio_usb flasher)
    add_subdirectory(vendor/pico-arduino-compat/arduino-compat)
    add_subdirectory(vendor/adafruit-dvi-hstx)
    add_subdirectory(vendor/Pico-PIO-USB)
    set(PORT PI_PICO)
    add_subdirectory(vendor/esp-serial-flasher)

    if(NOT DEFINED ENV{IDF_PATH})
        message(FATAL_ERROR "Fruit Jam requires ESP-IDF to build the modem firmware, set IDF_PATH to the path to ESP-IDF")
    endif()

    execute_process(COMMAND python "$ENV{IDF_PATH}/tools/idf_tools.py" export --format key-value OUTPUT_VARIABLE IDF_VARS)
    string(REPLACE "$PATH" "$ENV{PATH}" IDF_VARS "${IDF_VARS}") # this adds a newline and idk why
    string(REPLACE "\n" ";" IDF_VARS "${IDF_VARS}")
    set(ENV_VARS "")
    foreach(item IN LISTS IDF_VARS)
        #message(STATUS ${item})
        string(FIND "${item}" "=" eq_idx)
        if(NOT eq_idx EQUAL -1)
            string(SUBSTRING "${item}" 0 ${eq_idx} var_name)
            math(EXPR val_start "${eq_idx} + 1")
            string(SUBSTRING "${item}" ${val_start} -1 var_value)
            list(APPEND ENV_VARS "${var_name}=set:${var_value}")
        endif()
    endforeach()

    include(ExternalProject)
    ExternalProject_Add(esp32-modem
        SOURCE_DIR ${CMAKE_CURRENT_LIST_DIR}/esp32-modem
        INSTALL_COMMAND sh -c "printf '%08x\\0' `wc -c esp32-modem.bin | awk '{print \$1}'` && zlib-flate -compress < esp32-modem.bin" > ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem.bin.zlib
        CMAKE_ARGS -DIDF_TARGET=esp32c6
        CONFIGURE_ENVIRONMENT_MODIFICATION ${ENV_VARS}
        BUILD_ENVIRONMENT_MODIFICATION ${ENV_VARS}
        BUILD_ALWAYS ON)
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem.c
        COMMAND xxd -i -n esp32_modem_firmware ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem.bin.zlib | sed "s/^unsigned/const unsigned/" > ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem.c
        DEPENDS esp32-modem ${CMAKE_CURRENT_LIST_DIR}/esp32-modem/main/main.c)
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem_bootloader.c
        COMMAND xxd -i -n esp32_modem_bootloader_firmware ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem-prefix/src/esp32-modem-build/bootloader/bootloader.bin | sed "s/^unsigned/const unsigned/" > ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem_bootloader.c
        DEPENDS esp32-modem ${CMAKE_CURRENT_LIST_DIR}/esp32-modem/main/main.c)
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem_partition-table.c
        COMMAND xxd -i -n esp32_modem_partition_firmware ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem-prefix/src/esp32-modem-build/partition_table/partition-table.bin | sed "s/^unsigned/const unsigned/" > ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem_partition-table.c
        DEPENDS esp32-modem ${CMAKE_CURRENT_LIST_DIR}/esp32-modem/main/main.c)
    target_sources(craftos-pico2 PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem.c ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem_bootloader.c ${CMAKE_CURRENT_BINARY_DIR}/esp32-modem_partition-table.c)
    target_include_directories(craftos-pico2 PRIVATE ${CMAKE_CURRENT_LIST_DIR}/esp32-modem/main)

elseif(PICO_BOARD MATCHES pimoroni_pico_plus_2)
    message(STATUS "Building for Pimoroni Pico Plus 2")

    set(MY_LIBRARIES st7789 pico_graphics pico_cyw43_driver pico_cyw43_arch_lwip_sys_freertos pico_lwip pico_lwip_mbedtls pico_mbedtls)
    include(drivers/st7789/st7789)
    include(libraries/pico_graphics/pico_graphics)

else()
    message(FATAL_ERROR "Unsupported board: ${PICO_BOARD}")
endif()

pico_enable_stdio_usb(craftos-pico2 0)
pico_enable_stdio_uart(craftos-pico2 1)
pico_set_printf_implementation(craftos-pico2 compiler)

target_link_libraries(craftos-pico2 PRIVATE
    pico_multicore pico_stdlib pico_platform pico_flash pico_time pico_aon_timer pico_sync pico_async_context_freertos pico_audio_i2s pico_unique_id pico_rand
    hardware_pwm hardware_spi hardware_dma hardware_pio hardware_flash hardware_adc hardware_clocks hardware_timer
    rgbled
    FreeRTOS-Kernel FreeRTOS-Kernel-Heap4
    sparkfun_pico
    tinyusb_host
    craftos-base
    cmsis_core
    ${MY_LIBRARIES}
    #qoraal qoraal-http
)
pico_add_extra_outputs(craftos-pico2)

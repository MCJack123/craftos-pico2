add_library(pac-adafruit-dvi-hstx INTERFACE)

target_sources(pac-adafruit-dvi-hstx INTERFACE
    "${CMAKE_CURRENT_LIST_DIR}/adafruit-dvi-hstx/src/Adafruit_dvhstx.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/adafruit-dvi-hstx/src/drivers/dvhstx/audio_packet.c"
    "${CMAKE_CURRENT_LIST_DIR}/adafruit-dvi-hstx/src/drivers/dvhstx/audio_queue.c"
    "${CMAKE_CURRENT_LIST_DIR}/adafruit-dvi-hstx/src/drivers/dvhstx/dvhstx_audio.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/adafruit-dvi-hstx/src/drivers/dvhstx/dvhstx.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/adafruit-dvi-hstx/src/drivers/dvhstx/dvi.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/adafruit-dvi-hstx/src/drivers/dvhstx/font_cp437.c"
)

target_include_directories(pac-adafruit-dvi-hstx INTERFACE
    "${CMAKE_CURRENT_LIST_DIR}/adafruit-dvi-hstx/src"
)

if (NOT TARGET arduino-compat)
    add_subdirectory(../pico-arduino-compat/arduino-compat build_arduino-compat)
endif()

if (NOT TARGET pac-adafruit-gfx-library)
    add_subdirectory(../pico-arduino-compat/libs/adafruit-gfx-library build_adafruit-gfx-library)
endif()

target_link_libraries(pac-adafruit-dvi-hstx INTERFACE
    arduino-compat
    pac-adafruit-gfx-library
)

# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_replace_option_from_property(COMPILE_OPTIONS "-Werror" "-Wno-error")
idf_build_set_property(COMPILE_OPTIONS "-Wno-incompatible-pointer-types" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-int-conversion" APPEND)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
#idf_build_set_property(MINIMAL_BUILD ON)
project(esp32-modem)

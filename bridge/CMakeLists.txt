cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# INFO's version: git describe at configure time.
execute_process(COMMAND git describe --tags --always --dirty
    WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
    OUTPUT_VARIABLE PROJECT_VER OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT PROJECT_VER)
    set(PROJECT_VER "unknown")
endif()
# Only our component and what it requires (src/CMakeLists.txt REQUIRES).
set(COMPONENTS src __pio_env)
project(widscan58-bridge)
# No radio: the bridge must not transmit next to a 5.8 GHz receiver. Wi-Fi and
# Bluetooth are never started, and their drivers (and the PHY) are not even in
# the build. Fail if a dependency ever pulls one in.
idf_build_get_property(build_components BUILD_COMPONENTS)
foreach(radio esp_wifi bt esp_phy esp_coex wpa_supplicant)
    if(radio IN_LIST build_components)
        message(FATAL_ERROR "Widscan58 bridge: '${radio}' is in the build; the bridge must have no radio")
    endif()
endforeach()

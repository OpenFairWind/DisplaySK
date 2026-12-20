cmake_minimum_required(VERSION 3.16)

# ---- board profile -------------------------------------------------------
#   idf.py -B build/pc        -DMAST_BOARD=olimex_p4_pc               build
#   idf.py -B build/waveshare -DMAST_BOARD=waveshare_p4_module_devkit build
# Optional: -DMAST_CHIP_REV=v1|v3 (ESP32-P4 silicon revision, see profiles/).
# Each build directory keeps its own sdkconfig, so profiles never mix.
set(MAST_BOARD "olimex_p4_pc" CACHE STRING "Board profile (file name in profiles/ without .defaults)")
if(MAST_BOARD MATCHES "^olimex_p4_pc")
    set(_rev_default v1)
else()
    set(_rev_default v3)
endif()
set(MAST_CHIP_REV "${_rev_default}" CACHE STRING "ESP32-P4 chip revision family: v1 or v3")
set(_profile "${CMAKE_CURRENT_LIST_DIR}/profiles/${MAST_BOARD}.defaults")
if(NOT EXISTS "${_profile}")
    message(FATAL_ERROR "Unknown MAST_BOARD '${MAST_BOARD}'. Profiles: olimex_p4_pc, olimex_p4_pc_c6, waveshare_p4_module_devkit")
endif()
set(SDKCONFIG_DEFAULTS
    "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults"
    "${_profile}"
    "${CMAKE_CURRENT_LIST_DIR}/profiles/chip_rev_${MAST_CHIP_REV}.defaults")
if(NOT DEFINED SDKCONFIG)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
message(STATUS "Mast display: board ${MAST_BOARD}, ESP32-P4 ${MAST_CHIP_REV}.x")

# HDMI (LT8912B) support comes from the BSP snapshot in Olimex's repository.
# It drives both the ESP32-P4-PC's on-board bridge and the Olimex MIPI-HDMI
# module (same LT8912B, I2C on GPIO7/8, 2 DSI lanes, DSI PHY on LDO_VO3).
# Clone https://github.com/OLIMEX/ESP32-P4-PC next to this project, or set
# OLIMEX_P4PC to where you cloned it.
if(NOT DEFINED OLIMEX_P4PC)
    set(OLIMEX_P4PC "${CMAKE_CURRENT_LIST_DIR}/../../ESP32-P4-PC")
endif()
set(OLIMEX_BSP "${OLIMEX_P4PC}/SOFTWARE/ESP-IDF/p4_board_demo/components/esp-bsp/bsp/esp32_p4_function_ev_board")
if(NOT EXISTS "${OLIMEX_BSP}")
    message(FATAL_ERROR "Olimex BSP not found at ${OLIMEX_BSP}. Clone OLIMEX/ESP32-P4-PC or pass -DOLIMEX_P4PC=<path>.")
endif()
set(EXTRA_COMPONENT_DIRS "${OLIMEX_BSP}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(mast_display)

# Same workaround as Olimex's demo: esp_video (pulled in by the BSP) uses deprecated enums.
idf_component_get_property(esp_video_lib espressif__esp_video COMPONENT_LIB)
target_compile_options(${esp_video_lib} PRIVATE -Wno-deprecated-declarations)

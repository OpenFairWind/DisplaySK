# The firmware for Espressif's QEMU (machine esp32p4): firmware/main, unchanged, on stand-ins for
# what QEMU does not emulate (components/esp32_p4_function_ev_board). See run.sh and qemu.py.
cmake_minimum_required(VERSION 3.16)

set(FW "${CMAKE_CURRENT_LIST_DIR}/../../firmware")
# QEMU has the ROM of the v3 silicon: a v1 image does not boot there
set(SDKCONFIG_DEFAULTS "${FW}/sdkconfig.defaults" "${FW}/profiles/chip_rev_v3.defaults"
    "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.qemu")
if(NOT DEFINED SDKCONFIG)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
if(NOT DEFINED OLIMEX_P4PC)
    set(OLIMEX_P4PC "${FW}/../../ESP32-P4-PC")
endif()
# the same esp_lvgl_port as on the boards: LVGL task, software rotation, flush
set(LVGL_PORT "${OLIMEX_P4PC}/SOFTWARE/ESP-IDF/p4_board_demo/components/esp-bsp/components/esp_lvgl_port")
if(NOT EXISTS "${LVGL_PORT}")
    message(FATAL_ERROR "esp_lvgl_port not found at ${LVGL_PORT}. Clone OLIMEX/ESP32-P4-PC or pass -DOLIMEX_P4PC=<path>.")
endif()
set(EXTRA_COMPONENT_DIRS "${FW}/main" "${LVGL_PORT}" "${CMAKE_CURRENT_LIST_DIR}/components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(mast_display_qemu)

# QEMU names the FPU as the reason of an exception for its instructions, but not for a read of its
# rounding mode (frrm, the first thing printf does). ESP-IDF looks at the instruction itself on v1
# silicon: do that here too, in its exception vectors only.
idf_component_get_property(riscv_lib riscv COMPONENT_LIB)
target_compile_options(${riscv_lib} PRIVATE "$<$<COMPILE_LANGUAGE:ASM>:-DCONFIG_ESP32P4_SELECTS_REV_LESS_V3=1>")

cmake_minimum_required(VERSION 3.22)
set(IDF_TARGET esp32c3)
set(PCB3_CHANNEL 6 CACHE STRING "SoftAP channel")
if(NOT PCB3_CHANNEL MATCHES "^(1|6|11)$")
    message(FATAL_ERROR "Use channel 1, 6 or 11")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(pcb3_radio)

add_custom_target(check_radio ALL
    COMMAND "${PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/audit.py"
            "${CMAKE_OBJDUMP}" "${SDKCONFIG}" "${CMAKE_BINARY_DIR}/pcb3_radio.elf"
            "${CMAKE_BINARY_DIR}/bootloader/bootloader.elf"
    DEPENDS pcb3_radio.elf bootloader VERBATIM)


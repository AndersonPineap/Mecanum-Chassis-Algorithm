cmake_minimum_required(VERSION 3.22)
project(DriverBoard LANGUAGES C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
option(DRIVERBOARD_BT_HIGH "PE5 is high when HC-05 is connected" ON)
set(DRIVERBOARD_CALIBRATION_DIR "${CMAKE_CURRENT_SOURCE_DIR}/private/Ultimate" CACHE PATH "Directory with private vehicle.hpp")
set(DRIVERBOARD_KEY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/private/Ultimate/vehicle.pcb3key" CACHE FILEPATH "Path only, never enter a key on the command line")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(key_args)
if(DRIVERBOARD_KEY_FILE)
    list(APPEND key_args --from-file "${DRIVERBOARD_KEY_FILE}")
    message(STATUS "Ultimate private build. Protect generated files and images.")
else()
    message(STATUS "Ultimate without key: outputs disabled")
endif()
set(key_header "${CMAKE_CURRENT_BINARY_DIR}/vehicle_key.hpp")
add_custom_target(vehicle_key
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/Agent Scripts/provision.py"
            --header "${key_header}" ${key_args}
    BYPRODUCTS "${key_header}" VERBATIM)
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)
add_executable(DriverBoard
    Function/app.cpp Function/platform.cpp Function/motion.cpp Function/route.cpp
    Function/Security/control.cpp Function/Security/session.cpp
    Function/Security/output.cpp Function/Security/watch.cpp Function/Security/commit.cpp Function/Security/power_state.cpp
    Function/Telecommunication/serial_port.cpp Function/Telecommunication/link.cpp
    Function/Peripheral/i2c_bus.cpp Function/Peripheral/imu_step.cpp Function/Peripheral/oled.cpp Function/Peripheral/lb_monitor.cpp)
add_dependencies(DriverBoard vehicle_key)
add_subdirectory(cmake/stm32cubemx)
include(cmake/wire.cmake)
target_include_directories(DriverBoard PRIVATE
    Function Function/Security Function/Telecommunication Function/Peripheral
    "${CMAKE_CURRENT_BINARY_DIR}" "${DRIVERBOARD_CALIBRATION_DIR}")
target_link_libraries(DriverBoard stm32cubemx DriverBoard_wire)
target_compile_definitions(DriverBoard PRIVATE DRIVERBOARD_BT_HIGH=$<BOOL:${DRIVERBOARD_BT_HIGH}>)
target_compile_options(DriverBoard PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wextra;-Werror>)
add_custom_target(check_image ALL
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/Agent Scripts/audit.py" "$<TARGET_FILE:DriverBoard>"
    COMMAND ${CMAKE_OBJCOPY} -O ihex "$<TARGET_FILE:DriverBoard>" DriverBoard.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary "$<TARGET_FILE:DriverBoard>" DriverBoard.bin
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Scripts/Agent Scripts/verify_image.py" DriverBoard.bin DriverBoard.hex Ultimate
    DEPENDS DriverBoard VERBATIM)

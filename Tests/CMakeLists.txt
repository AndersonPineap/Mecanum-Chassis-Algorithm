cmake_minimum_required(VERSION 3.22)
project(ChassisHostTests LANGUAGES CXX)

enable_testing()

add_library(chassis_control STATIC ../App/chassis_control.cpp)
target_compile_features(chassis_control PUBLIC cxx_std_17)
target_include_directories(chassis_control PUBLIC ../App ../Protocol)

add_executable(chassis_control_test chassis_control_test.cpp)
target_link_libraries(chassis_control_test PRIVATE chassis_control)
add_test(NAME chassis_control COMMAND chassis_control_test)

add_executable(chassis_app_test chassis_app_test.cpp ../App/chassis_app.cpp)
target_include_directories(chassis_app_test PRIVATE fake_hal)
target_link_libraries(chassis_app_test PRIVATE chassis_control)
add_test(NAME chassis_app COMMAND chassis_app_test)
add_test(NAME chassis_pwm_start_failure COMMAND chassis_app_test pwm-failure)
add_test(NAME chassis_encoder_start_failure COMMAND chassis_app_test encoder-failure)
add_test(NAME chassis_wireless_status COMMAND chassis_app_test wireless-status)
add_test(NAME chassis_hc05_jog COMMAND chassis_app_test hc05-jog)
add_test(NAME chassis_oled_preview COMMAND chassis_app_test oled-preview)

set(connection_screen_test_sources connection_screen_test.cpp
    ../App/connection_screen.cpp ../App/connection_display.cpp
    ../App/oled_startup.cpp ../App/Fonts/connection_font.cpp)
foreach(target connection_screen_test connection_screen_full_test)
    add_executable(${target} ${connection_screen_test_sources})
    target_include_directories(${target} PRIVATE ../App ../Protocol fake_hal)
    target_compile_features(${target} PRIVATE cxx_std_17)
endforeach()
target_compile_definitions(connection_screen_test PRIVATE CHASSIS_OLED_SHOW_ESP32=0)
target_compile_definitions(connection_screen_full_test PRIVATE CHASSIS_OLED_SHOW_ESP32=1)
add_test(NAME connection_screen_full COMMAND connection_screen_full_test)
add_test(NAME connection_screen_waiting COMMAND connection_screen_test)
add_test(NAME connection_screen_early_data COMMAND connection_screen_test early-data)

add_executable(startup_clock_test startup_clock_test.cpp ../App/startup_clock.cpp)
target_include_directories(startup_clock_test PRIVATE ../App fake_hal)
target_compile_features(startup_clock_test PRIVATE cxx_std_17)
add_test(NAME startup_clock COMMAND startup_clock_test)

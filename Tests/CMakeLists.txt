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

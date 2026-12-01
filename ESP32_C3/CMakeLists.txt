cmake_minimum_required(VERSION 3.22)

file(TO_CMAKE_PATH "$ENV{IDF_PATH}" esp_idf_path)
list(APPEND EXTRA_COMPONENT_DIRS "${esp_idf_path}/examples/bluetooth/common/ble_uart")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(mecanum_wireless)

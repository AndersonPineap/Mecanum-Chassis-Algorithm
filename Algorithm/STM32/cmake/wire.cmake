# Shared V2 codec for the target and the host register model.
set(DRIVERBOARD_TINYCRYPT "${CMAKE_CURRENT_LIST_DIR}/../ThirdParty/TinyCrypt")
add_library(DriverBoard_wire STATIC
    "${CMAKE_CURRENT_LIST_DIR}/../Function/Telecommunication/wire.cpp"
    "${DRIVERBOARD_TINYCRYPT}/src/hmac.c"
    "${DRIVERBOARD_TINYCRYPT}/src/sha256.c"
    "${DRIVERBOARD_TINYCRYPT}/src/utils.c")
target_include_directories(DriverBoard_wire
    PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../Function" "${CMAKE_CURRENT_LIST_DIR}/../Function/Telecommunication"
    PRIVATE "${DRIVERBOARD_TINYCRYPT}/include")
target_compile_options(DriverBoard_wire PRIVATE -Wall -Wextra -Werror)

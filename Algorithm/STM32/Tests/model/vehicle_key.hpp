#pragma once
#ifdef STM32F407xx
#error Test key is for the host only
#endif
#include "wire.hpp"
namespace DriverBoard {
constexpr bool hasVehicleKey=TEST_KEYED;
constexpr Key vehicleKey{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
}

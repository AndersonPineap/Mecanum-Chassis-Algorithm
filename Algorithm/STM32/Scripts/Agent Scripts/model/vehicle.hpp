#pragma once
#ifdef STM32F407xx
#error Simulated fixture must never be used for a target build
#endif
#include "../synthetic.hpp"
#include "servo.hpp"
namespace DriverBoard {
constexpr int vehicleGyroSign=-1;
constexpr ServoLimits vehicleServoLimits{};
constexpr bool vehicleApproved=true;
inline Tuning vehicleTuning() {
    auto t=syntheticTuning();
    t.singlePhaseLB=true;
    t.counts[2]=443;
    return t;
}
}

#pragma once
#include "motion.hpp"
#include "servo.hpp"

namespace DriverBoard {
// Copy this file into a private calibration directory and select it explicitly in CMake.
// Bench requires an isolated fixture. Race also requires measured tuning and limits.
constexpr bool vehicleApproved=false;
constexpr int vehicleGyroSign=-1;
// Replace electrical endpoints with the verified per-channel pulse limits in us.
constexpr ServoLimits vehicleServoLimits{{500,500,500},{2500,2500,2500}};
inline Tuning vehicleTuning() {
    Tuning t;
    // DriverBoard as wired, LF RF LB RB. Positive = wheel top toward front.
    t.motorSign={1,-1,1,-1};
    // LB +1 is unsigned pass-through for B rising edges only. No direction inferred.
    t.encoderSign={-1,1,1,1};
    // Populate signs, counts, maximum count rates, speed and duty bounds,
    // both directional feed-forwards, PI, slew, reversal and heading parameters.
    // Set t.calibrated only after bench identification and independent validation.
    return t;
}
} // namespace DriverBoard


#pragma once
#include "motion.hpp"

namespace DriverBoard {
// Deliberately artificial host fixture. Never include it from a firmware target.
inline Tuning syntheticTuning() {
    Tuning t;
    t.calibrated=true;
    t.maxDuty=50;
    t.maxRpm=100;
    t.reverseMs=80;
    t.reverseTimeoutMs=400;
    t.reverseSamples=3;
    for(auto& g:t.wheel) g={{5,0.25f},{7,0.3f},0.2f,0.4f,100,200};
    t.pd={1,0.25f};
    t.lqr={2,0.5f};
    t.maxCorrection=10;
    t.settledDps=2;
    t.settleMs=60;
    t.holdMs=5000;
    return t;
}
} // namespace DriverBoard

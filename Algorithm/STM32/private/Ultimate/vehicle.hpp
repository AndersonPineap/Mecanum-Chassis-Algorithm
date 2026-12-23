/*
以下为本车的调参文件



*/

#pragma once
#include "motion.hpp"
#include "servo.hpp"

namespace DriverBoard {
// Private calibration for the current DriverBoard ground test only.
// Output enabled for controlled low-speed heading PD validation; do not share.
constexpr bool vehicleApproved=true;
constexpr int vehicleGyroSign=-1;
constexpr ServoLimits vehicleServoLimits{{500,500,500},{2500,2500,2500}};
inline Tuning vehicleTuning() {
    Tuning t;
    // 2026-12-22 hand-turn recheck: LF RF LB RB, positive wheel top toward front.
    t.motorSign={1,-1,1,-1};
    t.encoderSign={-1,1,1,1};
    t.counts={1773,1759,440,1768};
    t.maxCountsPerMs={20,20,5,20};
    t.minDriveDuty={10,10,8,15};
    t.maxDuty=35;
    t.maxRpm=70;
    t.reverseMs=150;
    t.reverseTimeoutMs=1000;
    t.reverseSamples=3;
    for(unsigned i=0;i<4;++i) {
        auto& g=t.wheel[i];
        g.kp=0.25f;
        g.ki=0.35f;
        g.rise=50.0f;
        g.fall=100.0f;
        if(i==2) {
            // LB single phase feedforward from 2026-12-23 steady sweep plus
            // ground-load compensation observed in 2026-12-23 ground runs.
            g.positive={3.0f,0.34f};
            g.negative={3.0f,0.34f};
        } else {
            // LF/RF/RB: 30 RPM forward/reverse bench loops settled at 13-14%.
            g.positive={7.0f,0.20f};
            g.negative={7.0f,0.20f};
        }
    }
    t.singlePhaseLB=true;
    // Second-round PD gains after ground tests showed heading correction too weak.
    t.pd={0.8f,0.15f};
    t.maxCorrection=12.0f;
    t.settledDps=2.0f;
    t.settleMs=100;
    t.holdMs=20000;
    t.maxHeadingErrorDeg=30;
    t.calibrated=true;
    return t;
}
} // namespace DriverBoard
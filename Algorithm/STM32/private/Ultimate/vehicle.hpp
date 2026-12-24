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
    t.counts={1773,1759,443,1768};
    t.maxCountsPerMs={20,20,5,20};
    t.minDriveDuty={10,10,8,15};
    // 2026-12-25 speed-up: raise duty ceiling and full-scale RPM; keep rotation caps in APP.
    t.maxDuty=80;
    t.maxRpm=150;
    t.reverseMs=100;
    t.reverseTimeoutMs=1500;
    t.reverseSamples=3;
    for(unsigned i=0;i<4;++i) {
        auto& g=t.wheel[i];
        // 2026-12-24 oil-paper log: RF lag removed at kp=0.30/ki=0.45.
        g.kp=0.30f;
        g.ki=0.45f;
        // Faster throttle response for the higher 150 RPM range.
        g.rise=100.0f;
        g.fall=100.0f;
        if(i==2) {
            // LB single phase open-loop feedforward. 2026-12-24 oil-paper log showed
            // LB still 2-6 rpm slow at 50 rpm; raised from {3.0, 0.34}.
            g.positive={3.2f,0.38f};
            g.negative={3.2f,0.38f};
        } else {
            // LF/RF/RB: 30 RPM forward/reverse bench loops settled at 13-14%.
            g.positive={7.0f,0.20f};
            g.negative={7.0f,0.20f};
        }
    }
    t.singlePhaseLB=true;
    // 2026-12-24 oil-paper logs: residual heading error 0.6-1.0 deg with yaw output
    // still <=4.1% (limit 12%). Raise angle to 2.2; keep rate 0.20 for 2 dps jitter.
    t.pd={2.2f,0.20f};
    t.maxCorrection=12.0f;
    t.settledDps=2.0f;
    t.settleMs=100;
    t.holdMs=20000;
    t.maxHeadingErrorDeg=30;
    // 2026-12-25 dedicated spin mode: 90 dps clockwise, 20% field-frame translation budget.
    t.spinRateDps=90.0f;
    t.spinKp=0.40f;
    t.spinKi=1.00f;
    t.spinLimit=55.0f;
    t.spinTranslate=20.0f;
    t.calibrated=true;
    return t;
}
} // namespace DriverBoard
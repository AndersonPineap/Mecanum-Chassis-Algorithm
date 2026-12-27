#pragma once
#include "motion.hpp"

namespace DriverBoard {
// Both starts face along the first leg. Body right points down at A, up at B.
struct AutoRoute {
    enum class Phase : uint8_t { Idle, Forward, Coast, Right, Settle, Done, Aborted };
    struct Plan {
        uint8_t id, forwardSpeed, rightSpeed;
        uint16_t forwardMm;
        uint8_t diameterMm, forwardTrim, rightTrim;
    };
    Phase phase=Phase::Idle;
    Plan plan{};
    float distance=0, heading=0;
    int command=0;
    bool active() const { return phase>=Phase::Forward && phase<=Phase::Settle; }
    bool lateral() const { return phase==Phase::Right || phase==Phase::Settle || phase==Phase::Done; }
    void start(const Plan& next,uint32_t now);
    void advance(const Wheels& increments,const Tuning& tuning,float rate,
                 uint32_t dt,uint32_t now,bool stopped);
    uint16_t progress() const;

private:
    float speed=0, variance=0, checkpoint=0;
    uint32_t progressAt=0, coastAt=0;
    bool corrected=false;
};
} // namespace DriverBoard

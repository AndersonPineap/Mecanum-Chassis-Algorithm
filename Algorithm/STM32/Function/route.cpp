#include "route.hpp"
#include <algorithm>
#include <cmath>

namespace DriverBoard {
void AutoRoute::start(const Plan& next,uint32_t now) {
    *this={};
    plan=next;
    phase=Phase::Forward;
    progressAt=now;
}

uint16_t AutoRoute::progress() const {
    return uint16_t(std::clamp(distance+0.5f,0.0f,8191.0f));
}

void AutoRoute::advance(const Wheels& inc,const Tuning& t,float rate,
                        uint32_t dt,uint32_t now,bool stopped) {
    if(!active()) return;
    const float seconds=dt*0.001f;
    heading+=rate*seconds;
    const bool right=lateral();
    const float circumference=3.14159265f*plan.diameterMm;
    const float scale=100.0f/(right ? plan.rightTrim : plan.forwardTrim);
    const auto travel=[&](unsigned i) {
        return inc[i]*t.encoderSign[i]*circumference/t.counts[i];
    };
    // LF=F+R+Y, RF=F-R-Y, RB=F+R-Y. Both estimates cancel yaw.
    // LB only measures unsigned speed and is excluded from signed odometry.
    const float deltaMm=0.5f*scale*(right ? travel(3)-travel(1) : travel(0)+travel(1));
    distance+=deltaMm;
    const float remaining=(right ? 700.0f : plan.forwardMm)-distance;

    // Scalar random-walk Kalman estimate of axial speed (mm/s) for coasting.
    // Initial noise model: 20 mm/s measurement noise and 15 mm/s per 20 ms step.
    // Raw distance stays independent of filter lag.
    variance+=225.0f*seconds/0.020f;
    const float gain=variance/(variance+400.0f);
    speed+=gain*(deltaMm/seconds-speed);
    variance*=1.0f-gain;

    if(phase==Phase::Coast || phase==Phase::Settle) {
        if(now-coastAt>1500) { phase=Phase::Aborted; return; }
        if(now-coastAt<250 || !stopped) return;
        // Do not report a completed leg after a large coast or a failed correction.
        if(remaining < -20 || (corrected && remaining>6)) {
            phase=Phase::Aborted;
            return;
        }
        if(remaining>6) {
            corrected=true;
            phase=right ? Phase::Right : Phase::Forward;
        } else if(right) {
            phase=Phase::Done;
            return;
        } else {
            phase=Phase::Right;
            distance=0;
            corrected=false;
        }
        speed=variance=0;
        checkpoint=distance;
        progressAt=now;
        return;
    }
    if(distance>=checkpoint+3) {
        checkpoint=distance;
        progressAt=now;
    }
    if(now-progressAt>=1500) {
        phase=Phase::Aborted;
        command=0;
        return;
    }
    const float lead=corrected ? 1.0f : std::clamp(speed*0.06f,2.0f,18.0f);
    if(remaining<=lead) {
        phase=right ? Phase::Settle : Phase::Coast;
        command=0;
        coastAt=now;
        return;
    }
    // Approach with a 400 mm/s² braking envelope and a low-speed floor.
    const int limit=right ? plan.rightSpeed : plan.forwardSpeed;
    const float maxSpeed=circumference*t.maxRpm*scale/60.0f;
    const float approach=100.0f*std::sqrt(800.0f*remaining)/maxSpeed;
    command=std::min(limit,corrected ? 15 : std::max(15,int(std::round(approach))));
}
} // namespace DriverBoard

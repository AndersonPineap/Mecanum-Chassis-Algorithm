#pragma once
#include "power_state.hpp"

namespace DriverBoard {
#ifdef DRIVERBOARD_PULSE
// Local bench only. One shot per reset, requiring a tap and a separate hold.
struct Pulse {
    enum Phase { Lock, Ready, Hold, Run, Done } phase=Lock;
    uint32_t at=0, stepped=0;
    unsigned selected=0, duty=0;
    static constexpr uint32_t limit=pulseDurationMs;
#ifdef DRIVERBOARD_DEADZONE
    unsigned target=0;
#ifdef DRIVERBOARD_STEADY
    static constexpr unsigned initialDuty[]={7,5,8,4};
#elif defined(DRIVERBOARD_REVERSE)
    static constexpr unsigned initialDuty[]={6,6,6,7};
#else
    static constexpr unsigned initialDuty[]={7,5,6,4};
#endif
#endif
    void finish() { phase=Done; duty=0; }
#if defined(DRIVERBOARD_AUTO) && defined(DRIVERBOARD_DEADZONE)
    // Automatic sweep: runs once after IMU calibration; SW2 press or reset aborts.
    struct Step { unsigned char wheel, duty; };
#ifdef DRIVERBOARD_STEADY
    static constexpr Step steps[]={
        {3,8},{3,8},{3,10},{3,10},{3,12},{3,12},{3,14},{3,14},{3,16},{3,16},{3,20},{3,20}};
    static constexpr uint32_t gapMs=1500;
#else
    static constexpr Step steps[]={
        {1,6},{1,6},{1,6},{1,7},{1,7},{1,7},{1,8},{1,8},{1,8},{1,9},{1,9},{1,9},
        {2,6},{2,6},{2,6},{2,7},{2,7},{2,7},{2,8},{2,8},{2,8},{2,9},{2,9},{2,9},
        {4,7},{4,7},{4,7},{4,8},{4,8},{4,8},{4,9},{4,9},{4,9},{4,10},{4,10},{4,10}};
    static constexpr uint32_t gapMs=1200;
#endif
    static constexpr unsigned stepCount=unsigned(sizeof(steps)/sizeof(steps[0]));
    unsigned autoIndex=0;
    uint32_t nextAt=0;
    void stepComplete(uint32_t now) { phase=Lock; duty=0; nextAt=now+gapMs; ++autoIndex; }
    void update(const Controller& c,uint32_t now) {
        if(phase==Done) return;
        if(pulseButton()) { finish(); return; }
        if(phase==Run) { if(!c.imu.ready(now)) finish(); return; }
        if(autoIndex>=stepCount) { finish(); return; }
        if(!c.imu.ready(now) || c.still<stationaryMs || debugging() || !watchdog) return;
        if(now<nextAt) return;
        const Step& s=steps[autoIndex];
        selected=s.wheel; target=s.duty; duty=s.duty; at=now; phase=Run;
    }
#else
    void update(const Controller& c,uint32_t now) {
        if(phase==Done) return;
        const bool key=pulseButton();
        if(phase==Run) {
            if(!key || now-at>=limit) finish();
#ifndef DRIVERBOARD_DEADZONE
            else if(now-stepped>=pulseStepMs && duty<pulseMaxPct) { ++duty; stepped=now; }
#endif
            return;
        }
        if(!c.imu.ready(now) || c.still<stationaryMs || debugging() || !watchdog) {
            phase=Lock; at=now; selected=0;
#ifdef DRIVERBOARD_DEADZONE
            target=0;
#endif
            return;
        }
        if(phase==Lock) {
            if(key) at=now;
            else if(now-at>=300) phase=Ready;
        } else if(phase==Ready) {
            if(selected && now-at>=10000) {
                selected=0;
#ifdef DRIVERBOARD_DEADZONE
                target=0;
#endif
            }
            if(key) { phase=Hold; at=now; }
        } else if(!key) {
            if(now-at>=50 && now-at<=450) {
                selected=selected%4+1;
#ifdef DRIVERBOARD_DEADZONE
                target=initialDuty[selected-1];
            } else if(selected && now-at>=500 && now-at<=1000) {
                target=target==pulseMaxPct ? 1u : target+1;
#endif
            }
            phase=Lock; at=now;
        } else if(now-at>=1200 && selected) {
            phase=Run; at=stepped=now;
#ifdef DRIVERBOARD_DEADZONE
            duty=target;
#else
            duty=1;
#endif
        }
    }
#endif
};
extern Pulse shot;
#ifdef DRIVERBOARD_LOOP
// Local bench only: one wheel at a time, PI + feedforward. DRIVERBOARD_REVERSE
// runs the same 30 RPM step in reverse; DRIVERBOARD_AUTO sweeps LF, RF, RB once.
struct Loop {
    enum Phase { Lock, Ready, Hold, Run, Done } phase=Lock;
    uint32_t at=0, runAt=0, stepAt=0;
    unsigned selected=0; // 1 LF, 2 RF, 3 RB (LB single-phase speed loop not implemented)
    int duty=0;
    float integral=0;
    static constexpr unsigned wheels[]={0,1,3};
    static constexpr unsigned count=3;
    static constexpr float ff=12.0f, kp=0.25f, ki=0.35f;
    unsigned wheel() const { return wheels[selected-1]; }
    void finish() { phase=Done; duty=0; integral=0; }
#ifdef DRIVERBOARD_AUTO
    static constexpr uint32_t gapMs=2000;
    unsigned autoIndex=0;
    uint32_t nextAt=0;
    void stepComplete(uint32_t now) {
        phase=Lock; duty=0; integral=0; selected=0; nextAt=now+gapMs; ++autoIndex;
    }
#endif
    void control(const Controller& c,uint32_t now) {
        if(phase!=Run || !selected || now-stepAt<20) return;
        const float dt=float(now-stepAt)/1000.0f;
        stepAt=now;
        const float error=float(int(loopTargetRpm)*loopSign)-float(c.rpm[wheel()]);
#ifdef DRIVERBOARD_REVERSE
        const float base=-ff+kp*error;
        const float low=float(std::max(-int(loopMaxDuty),duty-int(loopMaxRise)));
        const float high=float(std::min(0,duty+int(loopMaxRise)));
#else
        const float base=ff+kp*error;
        const float low=float(std::max(0,duty-int(loopMaxRise)));
        const float high=float(std::min(int(loopMaxDuty),duty+int(loopMaxRise)));
#endif
        const float out=integrateDuty(base,ki*error*dt,low,high,float(loopMaxDuty),integral);
        duty=int(out>=0?out+0.5f:out-0.5f);
    }
    void update(const Controller& c,uint32_t now) {
        if(phase==Done) return;
        const bool key=pulseButton();
#ifdef DRIVERBOARD_AUTO
        if(key) { finish(); return; }
        if(phase==Run) {
            if(now-runAt>=loopDurationMs) { stepComplete(now); return; }
            control(c,now);
            return;
        }
        if(!c.imu.ready(now) || c.still<stationaryMs || debugging() || !watchdog) return;
        if(autoIndex>=count) { finish(); return; }
        if(now<nextAt) return;
        selected=autoIndex+1;
        phase=Run; runAt=stepAt=now; duty=0; integral=0;
#else
        if(phase==Run) {
            if(!key || now-runAt>=loopDurationMs) { finish(); return; }
            control(c,now);
            return;
        }
        if(!c.imu.ready(now) || c.still<stationaryMs || debugging() || !watchdog) {
            phase=Lock; at=now; selected=0;
            return;
        }
        if(phase==Lock) {
            if(key) at=now;
            else if(now-at>=300) phase=Ready;
        } else if(phase==Ready) {
            if(selected && now-at>=10000) selected=0;
            if(key) { phase=Hold; at=now; }
        } else if(!key) {
            if(now-at>=50 && now-at<=450) selected=selected%count+1;
            phase=Lock; at=now;
        } else if(now-at>=1200 && selected) {
            phase=Run; runAt=stepAt=now; duty=0; integral=0;
        }
#endif
    }
};
extern Loop loop;
inline void benchFinish() { shot.finish(); loop.finish(); }
#else
inline void benchFinish() { shot.finish(); }
#endif
#endif
} // namespace DriverBoard

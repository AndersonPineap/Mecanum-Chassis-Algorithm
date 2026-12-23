#include "bench.hpp"

namespace DriverBoard {
#ifdef DRIVERBOARD_PULSE
Pulse shot;
#ifdef DRIVERBOARD_LOOP
Loop loop;
#endif
#ifndef DRIVERBOARD_LOOP
PulseInfo pulseInfo() {
    Guard lock;
    static const char* const states[]={"WAIT","READY","HOLD","RUN","DONE"};
    static const char* const names[]={"--","LF","RF","LB","RB"};
#ifdef DRIVERBOARD_DEADZONE
    const auto target=shot.target;
#else
    const auto target=pulseMaxPct;
#endif
    return {states[shot.phase],names[shot.selected],shot.selected?shot.selected-1:0,shot.duty,target};
}
#else
LoopInfo loopInfo() {
    Guard lock;
    static const char* const states[]={"WAIT","READY","HOLD","RUN","DONE"};
    static const char* const names[]={"--","LF","RF","RB"};
    return {states[loop.phase],names[loop.selected],loop.selected?loop.wheel():0,
            loop.duty,int(loopTargetRpm)*loopSign};
}
#endif
#endif
} // namespace DriverBoard

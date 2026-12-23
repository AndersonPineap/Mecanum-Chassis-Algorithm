#pragma once
#include <cstdint>
#include "motion.hpp"

namespace DriverBoard::lb {
constexpr unsigned index=2;
// One B rising edge per cycle. Provisional, verify with several marked turns.
constexpr uint32_t risesPerTurn=443;
struct Readout {
    uint32_t session=0, base[4]{};
    uint32_t rpm10=0, peak10=0;
    void clear(const Motion& m);
    void update(uint32_t pulses,uint32_t dt);
private:
    struct Sample { uint32_t pulses,dt; };
    Sample window[10]{};
    unsigned pos=0;
    uint32_t sum=0, elapsed=0;
};
extern Readout meter;
#ifdef DRIVERBOARD_PREVIEW
// UI model only. No connection to Motion commands or bridge registers.
struct Preview {
    enum Phase { Release, Idle, Hold, Sim, Blocked } phase=Release;
    unsigned wheel=0, percent=0;
    uint32_t since=0;
    const char* name() const {
        static const char* const wheels[]={"LF","RF","LB","RB"};
        return wheels[wheel];
    }
    const char* label() const {
        static const char* const states[]={"RELEASE","IDLE","HOLD","SIM","BLOCKED"};
        return states[phase];
    }
    void tick(uint32_t now,bool down,bool ready) {
        percent=0;
        if(!ready) { phase=Blocked; since=now; return; }
        if(phase==Blocked || phase==Release) {
            if(down) since=now;
            else if(now-since>=40) phase=Idle;
        } else if(phase==Idle) {
            if(down) { phase=Hold; since=now; }
        } else if(!down) {
            if(phase==Hold && now-since>=40 && now-since<500) wheel=(wheel+1)%4;
            phase=Release; since=now;
        } else if(now-since>=1800) {
            phase=Release; since=now;
        } else if(now-since>=800) {
            phase=Sim;
            const unsigned step=1+(now-since-800)/40;
            percent=step>15?15:step;
        }
    }
};
inline Preview preview;
#endif
void start();
bool running();
int line(char* out,unsigned size,uint32_t now,const Motion& m);
} // namespace DriverBoard::lb

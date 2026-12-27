#pragma once
#include <cstdint>

namespace DriverBoard {
// Snapshot of the shared bus before the first request, retained for USART3.
struct BusStartup {
    bool scl=false,sda=false,busy=false,ready=false;
    unsigned clocks=0;
};
inline BusStartup busStartup;

struct Indicators {
    bool started=false, playing=false, beeping=false, spinning=false;
    uint32_t startAt=0, spinAt=0, grb=0;
    static bool chime(uint32_t t) {
        // TMB12A03 has its own oscillator. Two pickups, a downbeat, a long finish.
        return t<60 || (t>=105 && t<165) || (t>=225 && t<325) || (t>=400 && t<620);
    }
    static uint32_t breathe(uint32_t now) {
        const uint32_t phase=now%2400;
        const uint32_t x=phase<=1200?phase:2400-phase;
        // Smoothstep between 2 and 30. Only the green byte is populated.
        const uint32_t p=x/10;
        return (2+(28*p*p*(360-2*p)+864000)/1728000)<<16;
    }
    void update(uint32_t now,bool spin=false,bool warn=false) {
        if(!started) { started=playing=true; startAt=now; }
        const uint32_t age=now-startAt;
        if(age>=620) playing=false;
        if(spin) {
            if(!spinning) { spinning=true; spinAt=now; }
            const uint32_t elapsed=now-spinAt;
            beeping=(playing && chime(age)) || elapsed<5000 || warn;
            // WS2812B is GRB: red is bits 15..8.
            grb=(elapsed%400<200)?0x0000ff00u:0u;
        } else {
            spinning=false;
            beeping=(playing && chime(age)) || warn;
            grb=breathe(age);
        }
    }
};
inline Indicators indicators;
} // namespace DriverBoard

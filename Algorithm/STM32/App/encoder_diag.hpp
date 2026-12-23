#pragma once
#include <cstdint>

namespace DriverBoard::ab {
constexpr const char* names[]={"LF","RF","LB","RB"};
struct Wheel {
    uint32_t a=0,b=0,skipped=0;
    uint8_t level=0,run=0,best=0,dir=0;
    void sample(uint8_t next) {
        const auto change=level^next;
        if(!change) return;
        const auto old=level;
        level=next;
        if(change&1) ++a;
        if(change&2) ++b;
        // Both bits changed between samples: ambiguous order, not a valid step.
        if(change==3) { ++skipped; run=0; return; }
        const uint8_t direction=(old^(next>>1))&1;
        if(direction!=dir) run=0;
        dir=direction;
        if(run<255) ++run;
        if(run>best) best=run;
    }
    const char* channel(uint32_t edges) const {
        if(edges>=16) return "OK";
        if(edges) return "FEW";
        return a>=32 || b>=32 ? "LOST" : "WAIT";
    }
    const char* status() const {
        const auto hi=a>b?a:b, lo=a>b?b:a;
        if(hi<32) return "WAIT";
        if(!lo) return a?"A_ONLY":"B_ONLY";
        if(lo<hi-hi/10 || skipped>hi/50 || best<16) return "CHECK";
        return "AB_OK";
    }
};
struct Capture {
    Wheel wheel[4]{};
    uint32_t session=0;
};
// Pair bit 0 = socket pin 3 (CH1), bit 1 = pin 4 (CH2).
constexpr uint8_t pack(uint32_t pa,uint32_t pb) {
    return ((pa>>15)&1) | ((pb>>2)&0x3e) | ((pa&3)<<6);
}
void start();
void clear();
Capture snapshot();
void rowText(char (&text)[32],unsigned i,const Wheel& w,bool counts);
int serialLine(char* text,unsigned size,uint32_t now,unsigned i,const Capture& capture);
} // namespace DriverBoard::ab

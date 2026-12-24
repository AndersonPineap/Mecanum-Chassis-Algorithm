#pragma once
#include <cstdint>
#include "motion.hpp"

namespace DriverBoard::lb {
constexpr unsigned index=2;
// One B rising edge per cycle.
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
void start();
bool running();
int line(char* out,unsigned size,uint32_t now,const Motion& m);
} // namespace DriverBoard::lb

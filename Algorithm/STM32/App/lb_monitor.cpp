#include "lb_monitor.hpp"
#include "tim.h"
#include <vehicle_key.hpp>
#include <cstdio>

namespace DriverBoard::lb {
#if defined(DRIVERBOARD_ULTIMATE)
static_assert(DRIVERBOARD_MODE==1,"Ultimate uses Race controls");
#elif defined(DRIVERBOARD_PULSE)
static_assert(DRIVERBOARD_MODE==2 && !hasVehicleKey,"Local pulse only");
#else
static_assert(DRIVERBOARD_MODE==0 && !hasVehicleKey,"LB is an unkeyed Monitor only");
#endif
Readout meter;
namespace {
// TIM4 is already clocked and mapped by CubeMX. Leave both pins as inputs.
// TI2FP2 is the sole trigger. PB6/TI1 has no path to the counter.
constexpr uint32_t source=TIM_TS_TI2FP2|TIM_SLAVEMODE_EXTERNAL1;
constexpr uint32_t inputs=TIM_CCMR1_CC1S_0|TIM_CCMR1_CC2S_0|TIM_CCMR1_IC2F_1|TIM_CCMR1_IC2F_2;
}
void start() {
    auto* t=htim4.Instance;
    t->CR1=0;
    t->SMCR=0;
    t->CCER=0;
    t->DIER=0;
    t->CR1=0; // DIR becomes writable again after leaving encoder mode.
    t->CCMR1=inputs;
    t->PSC=0;
    t->ARR=0xffff;
    t->EGR=TIM_EGR_UG;
    t->CNT=0;
    t->SR=0;
    t->SMCR=source;
    t->CCER=TIM_CCER_CC2E; // non-inverted, rising only
    t->CR1=TIM_CR1_CEN;
}
bool running() {
    const auto* t=htim4.Instance;
    return t->CR1==TIM_CR1_CEN && t->CCER==TIM_CCER_CC2E &&
           t->SMCR==source && t->CCMR1==inputs && t->PSC==0 && t->ARR==0xffff;
}
void Readout::clear(const Motion& m) {
    const uint32_t next=session+1;
    *this=Readout{};
    session=next;
    for(unsigned i=0;i<4;++i) base[i]=m.counter[i];
}
void Readout::update(uint32_t pulses,uint32_t dt) {
    // Only accepted 20..34 ms motion samples reach this window.
    auto& old=window[pos];
    sum=sum-old.pulses+pulses;
    elapsed=elapsed-old.dt+dt;
    old={pulses,dt};
    pos=(pos+1)%10;
    const auto divisor=risesPerTurn*elapsed;
    rpm10=divisor?(sum*600000u+divisor/2)/divisor:0;
    if(elapsed>=200 && rpm10>peak10) peak10=rpm10;
}
int line(char* out,unsigned size,uint32_t now,const Motion& m) {
    return std::snprintf(out,size,"LB_B,%lu,%lu,%lu,%lu,%lu,%lu,%lu\n",
        (unsigned long)now,(unsigned long)meter.session,(unsigned long)risesPerTurn,
        (unsigned long)m.counter[index],(unsigned long)(m.counter[index]-meter.base[index]),
        (unsigned long)meter.rpm10,(unsigned long)meter.peak10);
}
} // namespace DriverBoard::lb

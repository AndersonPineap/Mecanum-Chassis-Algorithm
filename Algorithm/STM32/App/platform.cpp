#include "app_internal.hpp"
#include "tim.h"
#ifdef DRIVERBOARD_ENCODER_AB
#include "encoder_diag.hpp"
#elif defined(DRIVERBOARD_MONITOR_LB)
#include "lb_monitor.hpp"
#endif

namespace DriverBoard {
Controller chassis;
unsigned page;
uint32_t sampled;
#ifdef DRIVERBOARD_PULSE
bool pulseButton() { return pressed(); }
#endif
namespace {
uint32_t previous[4];
TIM_HandleTypeDef* const encoder[]={&htim2,&htim3,&htim4,&htim5};
}
void measure() {
    const uint32_t now=ms, dt=now-sampled;
    if(dt<20) return;
    Wheels inc;
    for(unsigned i=0;i<4;i++) {
        auto* dev=encoder[i]->Instance;
#ifdef DRIVERBOARD_MONITOR_LB
        if(i==lb::index) {
            if(!lb::running()) { chassis.trip(Init,now); return; }
            const uint32_t value=dev->CNT;
            inc[i]=uint16_t(value-previous[i]); // unsigned, even through TIM4 wrap
            previous[i]=value;
            continue;
        }
#endif
        if(!(dev->CR1 & TIM_CR1_CEN) ||
           (dev->CCER & (TIM_CCER_CC1E|TIM_CCER_CC2E))!=(TIM_CCER_CC1E|TIM_CCER_CC2E)) {
            chassis.trip(Init,now);
            return;
        }
        uint32_t value=dev->CNT;
        inc[i]=delta(value,previous[i],i==1 || i==2);
        previous[i]=value;
    }
    sampled=now;
#ifdef DRIVERBOARD_MONITOR_LB
    const auto before=chassis.counter[lb::index];
#endif
    chassis.measure(inc,dt,now);
#ifdef DRIVERBOARD_MONITOR_LB
    const uint32_t accepted=chassis.counter[lb::index]-before;
    lb::meter.update(accepted,dt);
    chassis.rpm[lb::index]=int((lb::meter.rpm10+5)/10);
    if(accepted) chassis.still=0;
#endif
    if(!chassis.faults) reportYaw(chassis,now);
}
void startEncoders() {
    for(unsigned i=0;i<4;++i) {
#ifdef DRIVERBOARD_MONITOR_LB
        if(i==lb::index) {
            lb::start();
            if(!lb::running()) chassis.trip(Init,ms);
            previous[i]=encoder[i]->Instance->CNT;
            continue;
        }
#endif
        if(HAL_TIM_Encoder_Start(encoder[i],TIM_CHANNEL_ALL)!=HAL_OK) chassis.trip(Init,ms);
        previous[i]=encoder[i]->Instance->CNT;
    }
}
void button() {
#ifdef DRIVERBOARD_PULSE
    return;
#else
    const bool key=pressed();
#ifdef DRIVERBOARD_PREVIEW
    const auto t=ms;
    lb::preview.tick(t,key,!chassis.faults && chassis.imu.ready(t));
    return;
#endif
    static bool prior,stable;
    static uint32_t edge;
    const uint32_t now=ms;
    if(key!=prior) { edge=now; prior=key; }
    if(stable!=key && now-edge>=30) {
        stable=key;
#if (!defined(DRIVERBOARD_ENCODER_AB) && !defined(DRIVERBOARD_MONITOR_LB)) || defined(DRIVERBOARD_ULTIMATE)
        if(stable) page=(page+1)%3;
#endif
    }
#if defined(DRIVERBOARD_ENCODER_AB) || (defined(DRIVERBOARD_MONITOR_LB) && !defined(DRIVERBOARD_ULTIMATE))
    static bool down,cleared;
    static uint32_t since;
    if(stable && !down) { since=now; down=true; cleared=false; }
    if(stable && key && !cleared && now-since>=1000) {
#ifdef DRIVERBOARD_MONITOR_LB
        lb::meter.clear(chassis);
#else
        ab::clear();
#endif
        page=0;
        cleared=true;
    }
    if(!stable && down) {
        if(!cleared) page=(page+1)%3;
        down=false;
    }
#endif
#endif
}
namespace {
uint32_t entropy;
void refillImpl() {
    static uint32_t prior;
    static bool discardNext=false;
    const uint32_t sr=RNG->SR;
    if(sr & (RNG_SR_CECS|RNG_SR_SECS|RNG_SR_CEIS|RNG_SR_SEIS)) {
        // Invalidate cached entropy. HELLO fails closed until a healthy word is available.
        entropy=0;
        RNG->SR &= ~(RNG_SR_CEIS|RNG_SR_SEIS);
        if(sr & (RNG_SR_SECS|RNG_SR_SEIS)) {
            RNG->CR &= ~RNG_CR_RNGEN;
            RNG->CR |= RNG_CR_RNGEN;
            discardNext=true;
        }
        return;
    }
    if(entropy) return;
    if(sr & RNG_SR_DRDY) {
        const uint32_t value=RNG->DR;
        if(discardNext) { discardNext=false; return; }
        if(value && value!=prior) entropy=prior=value;
    }
}
}
void refill() { refillImpl(); }
uint32_t challenge() {
    refillImpl();
    const auto v=entropy;
    entropy=0;
    return v;
}
} // namespace DriverBoard

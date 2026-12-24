#include "hardware.hpp"
#include "power_state.hpp"
#include "output.hpp"
#include "watch.hpp"
#include <algorithm>

namespace DriverBoard {
extern "C" void DriverBoard_EarlySafe() {
    safePins();
    resetReason=RCC->CSR;
    RCC->CSR |= RCC_CSR_RMVF;
    // DriverBoard_Init latches Reset after a watchdog reboot; diagnostics still start.
}
extern "C" void DriverBoard_Fatal() {
    __disable_irq();
    safePins();
    disableOutputs();
    for(;;) __NOP();
}
bool reconcile(Controller& c) {
    bool changed=false;
    if(pending) {
        discardInput();
        c.trip(pending,ms);
        pending=0;
        changed=true;
    }
    for(uint8_t i=1;i<=2;++i) if(lostPorts & (1u<<i)) {
        discardInput(i);
        c.disconnect(i);
        lostPorts&=~(1u<<i);
        changed=true;
    }
    if(outputInterrupted) {
        discardInput();
        c.pauseMotion(ms);
        outputInterrupted=false;
        changed=true;
    }
    if(expired) { c.tick(ms); expired=false; changed=true; }
    return changed;
}
void commit(Controller& c) {
    Guard lock;
    reconcile(c);
    c.tick(ms);
    if(c.owner==2 && !bluetooth() && !c.outputPaused) c.pauseMotion(ms);
    if(powerInterrupted()) return;
    if(!bridgeAgrees()) { emergency(Pins); return; }
    if(!servoAgrees()) { emergency(Servo); return; }
    if(c.faults) {
        if(applied.on() || servoChannels(pulses) || watch.owner) disableOutputs();
        return;
    }
    watch.capture(c);
    if(c.outputPaused) {
        if(applied.on()) bridgeOff();
        if(servoChannels(pulses)) writeServos(c.servos,true);
        return;
    }
    if(!c.leased() && !servoChannels(c.servos) && !applied.on()) return;
    if(!c.keyed || !c.outputsApproved || (c.leased() && !c.owner) ||
       (c.unlocked && !c.race)) { emergency(Init); return; }
    if(auto f=hazard()) { protect(f); return; }
    const bool jog=c.channel==4;
    Frame next;
    if(!next.prepare(c.drive,c.tuning.motorSign,jog?jogDuty:c.tuning.maxDuty) ||
       !applied.allows(next) || (next.on() && !c.unlocked && !jog)) {
        emergency(Pins); return;
    }
    if(applied.on() && applied.direction!=next.direction) bridgeOff();
    if(next.on()) {
        const bool starting=!applied.on();
        if(starting) {
            GPIOD->BSRR=((255u^next.direction)<<16)|next.direction;
            pwm(next);
            TIM1->EGR=TIM_EGR_UG;
            TIM1->SR=0;
            TIM1->CCER=channels;
            TIM1->CR1=TIM_CR1_CEN;
            TIM1->BDTR=TIM_BDTR_MOE;
        } else if(!std::equal(next.compare,next.compare+4,applied.compare)) {
            TIM1->CR1|=TIM_CR1_UDIS;
            pwm(next);
            TIM1->CR1&=~TIM_CR1_UDIS;
        }
        applied=next;
        if(starting) {
            if(!bridgeAgrees(true)) { emergency(Pins); return; }
            if(auto f=hazard()) { protect(f); return; }
            GPIOA->BSRR=STBY_Pin;
            __DSB();
            for(unsigned i=0;i<32 && !stby();++i) __NOP();
        }
    }
    if(!bridgeAgrees()) { emergency(Pins); return; }
    writeServos(c.servos,!c.leased() || c.step.done || c.holdingGrip);
    if(!servoAgrees()) { emergency(Servo); return; }
    if(auto f=hazard()) protect(f);
}
void progress(uint32_t lastSample) {
    static uint32_t prior,halAt;
    static bool began;
    Guard lock;
    const uint32_t now=ms,hal=HAL_GetTick();
    if(now==prior) {
        if(began && hal-halAt>=hardProgressMs) emergency(Deadline);
        else if(began && hal-halAt>=foregroundMs) pauseOutputs();
        return;
    }
    if(!began || hal!=halAt) {
        if(now-prior>=hardProgressMs || now-lastSample>=hardProgressMs) emergency(Deadline);
        else if(now-prior>=foregroundMs || now-lastSample>=foregroundMs) pauseOutputs();
        if(!bridgeAgrees()) { emergency(Pins); return; }
        if(!servoAgrees()) { emergency(Servo); return; }
        began=true;
        prior=now;
        lastPoll=now;
        halAt=hal;
        lastHal=hal;
        if(watchdog) IWDG->KR=0xaaaa;
    }
}
} // namespace DriverBoard

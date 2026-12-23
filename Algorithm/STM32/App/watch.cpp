#include "watch.hpp"
#include "power_state.hpp"
#include "output.hpp"
#include "bench.hpp"
#include <algorithm>

namespace DriverBoard {
uint32_t hazard() {
    if(brownout() || (EXTI->PR & pvdLine)) return Power;
    if(!clockReady()) return Clock;
    if(ms-lastPoll>=foregroundMs) return Deadline;
    if(debugging() || !watchdog) return Init;
    if(ms-watch.imuAt>=ImuSensor::timeoutMs) return Imu;
    return 0;
}
void watchInit() {
    if(debugging()) return;
    IWDG->KR=0xcccc;
    IWDG->KR=0x5555;
    IWDG->PR=4;
    IWDG->RLR=224; // 450 ms at nominal 32 kHz LSI
    const uint32_t start=HAL_GetTick();
    while(IWDG->SR) if(HAL_GetTick()-start>=20) DriverBoard_Fatal();
    IWDG->KR=0xaaaa;
    watchdog=true;
}
void startProtection() {
    disableOutputs();
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    PWR->CR=(PWR->CR & ~PWR_CR_PLS) | PWR_CR_PLS | PWR_CR_PVDE;
    HAL_Delay(2);
    EXTI->PR=pvdLine;
    EXTI->RTSR |= pvdLine;
    EXTI->IMR |= pvdLine;
    HAL_NVIC_SetPriority(PVD_IRQn,0,0);
    HAL_NVIC_EnableIRQ(PVD_IRQn);
    if(brownout()) emergency(Power);
    watchInit();
    __HAL_RCC_TIM7_CLK_ENABLE();
    TIM7->PSC=83;
    TIM7->ARR=999;
    TIM7->EGR=TIM_EGR_UG;
    TIM7->SR=0;
    TIM7->DIER=TIM_DIER_UIE;
    HAL_NVIC_SetPriority(TIM7_IRQn,1,0);
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
    lastHal=HAL_GetTick();
    lastCycle=DWT->CYCCNT;
    TIM7->CR1=TIM_CR1_CEN;
}
void emergency(uint32_t reason) {
    Guard lock;
    disableOutputs();
#ifdef DRIVERBOARD_PULSE
    benchFinish();
#endif
    pending|=reason;
}
void pauseOutputs() {
    Guard lock;
    bridgeOff();
    if(servoChannels(pulses)) writeServos(watch.neutral,true);
    watch.paused=true;
    watch.stepLimit=0;
#ifdef DRIVERBOARD_PULSE
    benchFinish();
#endif
    outputInterrupted=true;
}
bool powerInterrupted(bool edge) {
    if(!edge && !brownout() && !(EXTI->PR & pvdLine)) {
        powerLow=false;
        return false;
    }
    if(!powerLow) {
        powerLow=true;
        powerLowAt=ms;
        disableOutputs(); // Undervoltage always cuts both timer outputs immediately.
#ifdef DRIVERBOARD_PULSE
        benchFinish();
#endif
        outputInterrupted=true;
    }
    if(ms-powerLowAt>=powerConfirmMs) emergency(Power);
    return true;
}
void protect(uint32_t reason) {
    if(reason==Deadline || reason==Imu) pauseOutputs();
    else if(reason==Power) powerInterrupted();
    else emergency(reason);
}
void linkInterrupted(uint8_t source) {
    Guard lock;
    if(watch.owner==source) pauseOutputs();
}
void linkLost(uint8_t source) {
    Guard lock;
    if(watch.owner==source) {
        disableOutputs();
    }
    lostPorts|=1u<<source;
}
extern "C" void PVD_IRQHandler() {
    Guard lock;
    powerInterrupted(true);
    EXTI->PR=pvdLine;
}
extern "C" void TIM7_IRQHandler() {
    TIM7->SR=0;
    const uint32_t cycle=DWT->CYCCNT;
    const uint32_t elapsed=cycle-lastCycle;
    lastCycle=cycle;
    // Count elapsed clock cycles so masked timer interrupts cannot extend a lease.
    partialCycles+=elapsed%cyclesPerMs;
    ms+=elapsed/cyclesPerMs+partialCycles/cyclesPerMs;
    partialCycles%=cyclesPerMs;
    Guard lock;
    const uint32_t progressAge=std::max(uint32_t(ms-lastPoll),HAL_GetTick()-lastHal);
    const bool lateTimer=elapsed>cyclesPerMs*10;
    lateTimerTicks=lateTimer?lateTimerTicks+1:0;
    if(elapsed>hardInterruptCycles || lateTimerTicks>=3 || progressAge>=hardProgressMs) {
        emergency(Deadline); return;
    }
    if(lateTimer || progressAge>=foregroundMs) {
        pauseOutputs(); return;
    }
    if(powerInterrupted()) return;
    if(!clockReady()) { emergency(Clock); return; }
#ifdef DRIVERBOARD_PULSE
#ifdef DRIVERBOARD_LOOP
    if(applied.on()) {
#ifdef DRIVERBOARD_AUTO
        if(pulseButton()) { bridgeOff(); loop.finish(); return; }
        if(loop.phase!=Loop::Run || ms-loop.runAt>=loopDurationMs) {
            bridgeOff();
            if(loop.phase==Loop::Run) loop.stepComplete(ms); else loop.finish();
            return;
        }
#else
        if(!pulseButton() || loop.phase!=Loop::Run || ms-loop.runAt>=loopDurationMs) {
            bridgeOff(); loop.finish(); return;
        }
#endif
        if(auto f=hazard()) { protect(f); return; }
        if(!bridgeAgrees() || !servoAgrees()) { emergency(Pins); return; }
    }
#else
    if(applied.on()) {
#ifdef DRIVERBOARD_AUTO
        if(pulseButton()) { bridgeOff(); shot.finish(); return; }
        if(shot.phase!=Pulse::Run || ms-shot.at>=Pulse::limit) {
            bridgeOff();
            if(shot.phase==Pulse::Run) shot.stepComplete(ms); else shot.finish();
            return;
        }
#else
        if(!pulseButton() || shot.phase!=Pulse::Run || ms-shot.at>=Pulse::limit) {
            bridgeOff(); shot.finish(); return;
        }
#endif
        if(auto f=hazard()) { protect(f); return; }
        if(!bridgeAgrees() || !servoAgrees()) { emergency(Pins); return; }
    }
#endif
#endif
    if(bluetooth()) btLow=btDown=false;
    else {
        if(!btLow) { btLow=true; btLowAt=ms; }
        if(!btDown && ms-btLowAt>=btDisconnectMs) { btDown=true; linkLost(2); }
        else if(watch.owner==2 && !watch.paused && (watch.leased || servoChannels(pulses))) pauseOutputs();
    }
    if(watch.leased || watch.race || watch.bench || servoChannels(pulses)) {
        if(!watch.paused && (watch.leased || servoChannels(pulses))) {
            if(auto f=hazard()) { protect(f); return; }
        }
        if(!bridgeAgrees()) { emergency(Pins); return; }
        if(!servoAgrees()) { emergency(Servo); return; }
    }
    if(watch.lost(ms)) linkLost(watch.owner);
    if(watch.expired(ms)) {
        pauseOutputs();
        expired=true;
    }
    if(watch.motionExpired(ms)) pauseOutputs();
    if(watch.stepLimit && ms-watch.stepAt>=watch.stepLimit) {
        writeServos(watch.neutral,true);
        watch.stepLimit=0;
    }
}
} // namespace DriverBoard

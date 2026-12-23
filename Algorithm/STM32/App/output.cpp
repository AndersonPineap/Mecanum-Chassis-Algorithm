#include "output.hpp"
#include "power_state.hpp"

namespace DriverBoard {
void safePins() {
    __HAL_RCC_GPIOA_CLK_ENABLE();
    GPIOA->BSRR=uint32_t(STBY_Pin)<<16;
    GPIOA->MODER=(GPIOA->MODER & ~(3u<<24)) | (1u<<24);
    __HAL_RCC_GPIOD_CLK_ENABLE();
    GPIOD->BSRR=0xff0000;
    GPIOD->MODER=(GPIOD->MODER & 0xffff0000u) | 0x5555u;
    __DSB();
}
void pwm(const Frame& f) {
    TIM1->CCR1=f.compare[0]; TIM1->CCR2=f.compare[1];
    TIM1->CCR3=f.compare[2]; TIM1->CCR4=f.compare[3];
}
void bridgeOff() {
    GPIOA->BSRR=uint32_t(STBY_Pin)<<16;
    __DSB();
    if(RCC->APB2ENR & RCC_APB2ENR_TIM1EN) {
        TIM1->BDTR=0;
        TIM1->CCER=0;
        TIM1->DIER=0;
        TIM1->CR1=0;
        pwm(Frame{});
        TIM1->EGR=TIM_EGR_UG;
        TIM1->SR=0;
    }
    GPIOD->BSRR=0xff0000;
    applied={};
}
void disableOutputs() {
    bridgeOff();
    if(RCC->APB2ENR & RCC_APB2ENR_TIM8EN) {
        TIM8->BDTR=0;
        TIM8->CCER=0;
        TIM8->DIER=0;
        TIM8->CR1=0;
        TIM8->CCR1=0; TIM8->CCR2=0; TIM8->CCR3=0;
        TIM8->EGR=TIM_EGR_UG;
        TIM8->SR=0;
    }
    pulses={};
    latched={};
    watch={};
}
uint32_t servoChannels(const Servos& s) {
    return (s.us[0]?TIM_CCER_CC1E:0) | (s.us[1]?TIM_CCER_CC2E:0) | (s.us[2]?TIM_CCER_CC3E:0);
}
void writeServos(Servos& s,bool keepLatched) {
#if DRIVERBOARD_MODE != 0
    const bool pendingClaw=pulses.us[2]!=latched.us || pulses.grip!=latched.angle;
    if(s.us==pulses.us && s.grip==pulses.grip && !(keepLatched && pendingClaw)) return;
    const bool start=!servoChannels(pulses);
    // RM0090 §17.4.1. Freeze shadow transfers while sampling UIF and replacing
    // all preloads. Never wait for the next pulse or issue UG on a running TIM8.
    TIM8->CR1|=TIM_CR1_UDIS;
    __DSB();
    if(TIM8->SR & TIM_SR_UIF) latched={pulses.us[2],pulses.grip};
    if(keepLatched) {
        s.grip=latched.angle;
        s.us[2]=latched.us; // zero also deselects a never-pulsed channel
    }
    TIM8->SR=0;
    TIM8->CCR1=s.us[0]; TIM8->CCR2=s.us[1]; TIM8->CCR3=s.us[2];
    TIM8->CCER=servoChannels(s);
    TIM8->CR1&=~TIM_CR1_UDIS;
    if(start) {
        TIM8->EGR=TIM_EGR_UG;
        TIM8->SR=0;
        TIM8->CR1=TIM_CR1_CEN;
        TIM8->BDTR=TIM_BDTR_MOE;
        latched={s.us[2],s.grip};
    }
    pulses=s;
    watch.neutral.grip=s.grip;
    watch.neutral.us[2]=s.us[2];
#else
    (void)s;
    (void)keepLatched;
#endif
}
bool bridgeAgrees(bool beforeEnable) {
    const bool on=applied.on();
    return stby()==(on && !beforeEnable) && (GPIOA->MODER & (3u<<24))==(1u<<24) &&
        (GPIOD->MODER & 0xffffu)==0x5555u && (GPIOD->IDR & 255)==applied.direction &&
        TIM1->PSC==0 && TIM1->ARR==8399 && TIM1->DIER==0 &&
        TIM1->CCMR1==0x6868 && TIM1->CCMR2==0x6868 &&
        TIM1->CR1==(on?TIM_CR1_CEN:0) && TIM1->CCER==(on?channels:0) &&
        TIM1->BDTR==(on?TIM_BDTR_MOE:0) &&
        TIM1->CCR1==applied.compare[0] && TIM1->CCR2==applied.compare[1] &&
        TIM1->CCR3==applied.compare[2] && TIM1->CCR4==applied.compare[3];
}
bool servoAgrees() {
    const auto mask=servoChannels(pulses);
    return TIM8->PSC==167 && TIM8->ARR==19999 && TIM8->DIER==0 &&
        TIM8->CCMR1==0x6868 && TIM8->CCMR2==0x68 && TIM8->CCER==mask &&
        TIM8->BDTR==(mask?TIM_BDTR_MOE:0) && TIM8->CR1==(mask?TIM_CR1_CEN:0) &&
        TIM8->CCR1==pulses.us[0] && TIM8->CCR2==pulses.us[1] && TIM8->CCR3==pulses.us[2];
}
// Called under the same Guard as commit. UIF stays set until the next write.
uint8_t appliedGrip() {
    return (TIM8->SR & TIM_SR_UIF) ? pulses.grip : latched.angle;
}
} // namespace DriverBoard

#pragma once
#include "main.h"
constexpr uint32_t TIM_TS_TI2FP2=0x60,TIM_SLAVEMODE_EXTERNAL1=7,
                   TIM_CCMR1_CC1S_0=1,TIM_CCMR1_CC2S_0=0x100,
                   TIM_CCMR1_IC2F_1=0x2000,TIM_CCMR1_IC2F_2=0x4000;
struct TIM_HandleTypeDef { Timer* Instance; };
inline TIM_HandleTypeDef htim2{&timers[2]},htim3{&timers[3]},htim4{&timers[4]},htim5{&timers[5]};
inline int HAL_TIM_Encoder_Start(TIM_HandleTypeDef* h,int) {
    if(failEncoder && h==&htim4) return 1;
    h->Instance->CR1=1;
    h->Instance->CCER=17;
    return HAL_OK;
}

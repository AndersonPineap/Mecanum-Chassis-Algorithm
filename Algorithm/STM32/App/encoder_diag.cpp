#include "encoder_diag.hpp"
#include "hardware.hpp"
#include "tim.h"
#include <vehicle_key.hpp>
#include <algorithm>
#include <cstdio>

namespace DriverBoard::ab {
static_assert(DRIVERBOARD_MODE==0 && !hasVehicleKey,"EncoderAB is unkeyed Monitor only");
namespace {
Capture live;
uint8_t previous;
uint8_t pins() {
    const auto pa=GPIOA->IDR;
    const auto pb=GPIOB->IDR;
    return pack(pa,pb);
}
}
void clear() {
    Guard lock;
    previous=pins();
    ++live.session;
    for(unsigned i=0;i<4;++i) {
        live.wheel[i]={};
        live.wheel[i].level=(previous>>(2*i))&3;
    }
}
Capture snapshot() {
    Guard lock;
    return live;
}
void start() {
    clear();
    __HAL_RCC_TIM6_CLK_ENABLE();
    TIM6->PSC=83; // APB1 timer 84 MHz -> 1 MHz
    TIM6->ARR=49; // 20 kHz. Hand rotation only.
    TIM6->EGR=TIM_EGR_UG;
    TIM6->SR=0;
    TIM6->DIER=TIM_DIER_UIE;
    HAL_NVIC_SetPriority(TIM6_DAC_IRQn,6,0);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
    TIM6->CR1=TIM_CR1_CEN;
}
extern "C" void TIM6_DAC_IRQHandler() {
    TIM6->SR=0;
    const auto levels=pins();
    if(levels==previous) return;
    previous=levels;
    for(unsigned i=0;i<4;++i) live.wheel[i].sample((levels>>(2*i))&3);
}
void rowText(char (&text)[32],unsigned i,const Wheel& w,bool counts) {
    if(counts) {
        std::snprintf(text,sizeof text,"%s %6lu %6lu %u%u",names[i],
            std::min(999999ul,(unsigned long)w.a),std::min(999999ul,(unsigned long)w.b),
            unsigned(w.level&1),unsigned(w.level>>1));
    } else {
        std::snprintf(text,sizeof text,"%s %-4s %-4s %s",names[i],w.channel(w.a),w.channel(w.b),w.status());
        for(char* p=text;*p;++p) if(*p=='_') *p=' ';
    }
}
int serialLine(char* text,unsigned size,uint32_t now,unsigned i,const Capture& capture) {
    const auto& w=capture.wheel[i];
    return std::snprintf(text,size,"AB,%lu,%lu,%s,%u,%u,%lu,%lu,%lu,%u,%s\n",
        (unsigned long)now,(unsigned long)capture.session,names[i],
        unsigned(w.level&1),unsigned(w.level>>1),(unsigned long)w.a,(unsigned long)w.b,
        (unsigned long)w.skipped,unsigned(w.best),w.status());
}
} // namespace DriverBoard::ab

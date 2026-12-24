#pragma once
// Peripheral subset for host tests. This models register intent, not electrical timing.
#include <cstdint>
#include "check.hpp"
constexpr uint32_t STBY_Pin=1<<12, PAGE_Pin=1<<12, BT_STATE_Pin=1<<5;
constexpr uint32_t TIM_CCER_CC1E=1, TIM_CCER_CC2E=16, TIM_CCER_CC3E=256, TIM_CCER_CC4E=4096;
constexpr uint32_t TIM_BDTR_MOE=0x8000,TIM_BDTR_AOE=0x4000,TIM_EGR_UG=1,TIM_CR1_CEN=1,
                   TIM_CR1_UDIS=2,TIM_DIER_UIE=1,TIM_SR_UIF=1,TIM_CHANNEL_ALL=0x3c;
constexpr uint32_t RCC_CR_HSION=1,RCC_CR_HSIRDY=2,RCC_CR_HSEON=1<<16,RCC_CR_CSSON=1<<19,
                   RCC_CR_PLLON=1<<24,RCC_PLLCFGR_PLLSRC=1<<22,RCC_PLLCFGR_PLLSRC_HSI=0,
                   RCC_PLLCFGR_PLLM=63,RCC_PLLCFGR_PLLN=0x7fc0,RCC_PLLCFGR_PLLN_Pos=6,
                   RCC_PLLCFGR_PLLP=0x30000,RCC_PLLCFGR_PLLQ=0xf000000,RCC_PLLCFGR_PLLQ_Pos=24,
                   RCC_CFGR_HPRE=0xf0,RCC_CFGR_PPRE1=0x1c00,RCC_CFGR_PPRE2=0xe000,
                   RCC_CFGR_PPRE1_DIV4=0x1400,RCC_CFGR_PPRE2_DIV2=0x8000;
constexpr uint32_t RCC_APB2ENR_TIM1EN=1,RCC_APB2ENR_TIM8EN=2,
                   RCC_CR_PLLRDY=1<<25,RCC_CFGR_SWS=12,RCC_CFGR_SWS_PLL=8,RCC_CSR_RMVF=1<<24,
                   RCC_CSR_IWDGRSTF=1u<<29,RCC_CSR_WWDGRSTF=1u<<30,RCC_CSR_BORRSTF=1u<<25,
                   RCC_CSR_SFTRSTF=1u<<28,RCC_CSR_LPWRRSTF=1u<<31,RCC_CSR_PORRSTF=1u<<27;
constexpr uint32_t PWR_CSR_PVDO=4,PWR_CR_PLS=0xe0,PWR_CR_PVDE=0x10,CoreDebug_DHCSR_C_DEBUGEN_Msk=1,
                   CoreDebug_DEMCR_TRCENA_Msk=1<<24,DWT_CTRL_CYCCNTENA_Msk=1,
                   RNG_CR_RNGEN=4,RNG_SR_CECS=2,RNG_SR_SECS=4,RNG_SR_CEIS=32,RNG_SR_SEIS=64,RNG_SR_DRDY=1;
constexpr uint32_t USART_CR1_RXNEIE=32,USART_CR1_TXEIE=128,USART_SR_ORE=8,USART_SR_NE=4,
                   USART_SR_FE=2,USART_SR_PE=1,USART_SR_RXNE=32,USART_SR_TXE=128;
inline uint32_t halMs,mask,opens;
inline bool failEncoder;
inline uint32_t __get_PRIMASK(){return mask;}
inline void __set_PRIMASK(uint32_t m){mask=m;}
inline void __disable_irq(){mask=1;}
inline void __DSB(){}
inline void __DMB(){}
struct Parked {};
inline unsigned nopCount;
inline void __NOP(){ if(++nopCount>60200) throw Parked{}; }
inline void __HAL_RCC_GPIOA_CLK_ENABLE(){}
inline void __HAL_RCC_GPIOD_CLK_ENABLE(){}
inline void __HAL_RCC_GPIOC_CLK_ENABLE(){}
inline void __HAL_RCC_RNG_CLK_ENABLE(){}
inline void __HAL_RCC_TIM7_CLK_ENABLE(){}
inline uint32_t HAL_GetTick(){return halMs;}
inline void HAL_Delay(unsigned n){halMs+=n;}
inline uint32_t HAL_RCC_GetSysClockFreq(){return 168000000;}
inline uint32_t HAL_RCC_GetPCLK1Freq(){return 42000000;}
inline uint32_t HAL_RCC_GetPCLK2Freq(){return 84000000;}
constexpr int PVD_IRQn=1,TIM7_IRQn=55,HAL_OK=0;
inline void HAL_NVIC_SetPriority(int,int,int){}
inline void HAL_NVIC_EnableIRQ(int){}
struct Timer {
    uint32_t CR1=0,BDTR=0,CCER=0,DIER=0,CCR1=0,CCR2=0,CCR3=0,CCR4=0,SR=0,EGR=0,
             ARR=8399,PSC=0,CCMR1=0x6868,CCMR2=0x6868,CNT=0,SMCR=0;
};
inline Timer timers[9];
inline auto *TIM1=&timers[1], *TIM7=&timers[7], *TIM8=&timers[8];
struct TestPins {
    uint32_t MODER=0, IDR=0;
    struct SetReset {
        TestPins& p;
        void operator=(uint32_t v);
    } BSRR{*this};
};
inline TestPins a,c,d,e;
inline auto *GPIOA=&a,*GPIOC=&c,*GPIOD=&d,*GPIOE=&e;
inline void TestPins::SetReset::operator=(uint32_t v){
    if(&p==GPIOA && (v & STBY_Pin)) {
        ++opens;
        CHECK(mask && !(p.IDR&STBY_Pin) && TIM1->BDTR==TIM_BDTR_MOE);
        CHECK(TIM1->CCER==0x1111 && TIM1->CR1==1 && TIM1->EGR==1);
        const uint32_t compare[]={TIM1->CCR1,TIM1->CCR2,TIM1->CCR3,TIM1->CCR4};
        CHECK(TIM1->CCR1 || TIM1->CCR2 || TIM1->CCR3 || TIM1->CCR4);
        for(int i=0;i<4;i++) {
            auto pair=(d.IDR>>(i*2))&3;
            CHECK(compare[i] ? (pair==1 || pair==2) : pair==3);
        }
    }
    p.IDR=(p.IDR&~(v>>16))|(v&65535);
}
struct USART_TypeDef {uint32_t CR1=0,SR=0,DR=0;};
inline USART_TypeDef serial[3];
inline auto *USART2=&serial[0],*UART4=&serial[1],*USART3=&serial[2];
struct Registers {
    uint32_t CR=0,SR=0,CSR=0,DR=0,DHCSR=0,DEMCR=0,CTRL=0,CYCCNT=0,KR=0,PR=0,RLR=0,
             APB2ENR=3,CFGR=0,PLLCFGR=0,RTSR=0,IMR=0;
};
inline Registers regs[7];
inline auto *CoreDebug=&regs[0],*DWT=&regs[1],*RNG=&regs[2],*RCC=&regs[3],*PWR=&regs[4],*IWDG=&regs[5];
struct Exti {
    struct WriteClear {
        uint32_t bits=0;
        void operator=(uint32_t n){bits&=~n;}
        operator uint32_t() const{return bits;}
    } PR;
    uint32_t RTSR=0,IMR=0;
};
inline Exti exti;
inline auto *EXTI=&exti;

#pragma once
#include "main.h"
#include "drive.hpp"
#include "DriverBoard.h"
namespace DriverBoard {
struct Guard {
    const uint32_t mask=__get_PRIMASK();
    Guard(){ __disable_irq(); }
    ~Guard(){ __set_PRIMASK(mask); }
    Guard(const Guard&)=delete;
};
inline bool pressed(){ return !(GPIOC->IDR & PAGE_Pin); }
inline bool bluetooth(){ return bool(GPIOE->IDR & BT_STATE_Pin)==bool(DRIVERBOARD_BT_HIGH); }
inline bool debugging(){ return CoreDebug->DHCSR & CoreDebug_DHCSR_C_DEBUGEN_Msk; }
inline bool brownout(){ return PWR->CSR & PWR_CSR_PVDO; }
inline bool stby(){ return GPIOA->IDR & STBY_Pin; }

extern volatile uint32_t ms;
extern uint32_t resetReason;
#ifdef DRIVERBOARD_PULSE
inline constexpr unsigned pulseMaxPct=20, pulseStepMs=8;
#ifdef DRIVERBOARD_STEADY
// LB steady-state PWM-speed sweep: 2 s constant duty, release or timeout cuts.
inline constexpr uint32_t pulseDurationMs=2000;
#elif defined(DRIVERBOARD_DEADZONE)
inline constexpr uint32_t pulseDurationMs=80;
#else
inline constexpr uint32_t pulseDurationMs=pulseMaxPct*pulseStepMs;
#endif
static_assert(pulseMaxPct<=20 && pulseDurationMs<=2000);
struct PulseInfo { const char* phase; const char* name; unsigned index,duty,target; };
PulseInfo pulseInfo();
bool pulseButton();
#ifdef DRIVERBOARD_LOOP
inline constexpr unsigned loopTargetRpm=30, loopMaxDuty=20, loopMaxRise=1;
inline constexpr uint32_t loopDurationMs=3000;
#ifdef DRIVERBOARD_REVERSE
inline constexpr int loopSign=-1;
#else
inline constexpr int loopSign=1;
#endif
struct LoopInfo { const char* phase; const char* name; unsigned index; int duty,target; };
LoopInfo loopInfo();
#endif
#endif
void startProtection();
void emergency(uint32_t reason);
void linkLost(uint8_t source);
void linkInterrupted(uint8_t source);
bool reconcile(Controller& c); // called with interrupts masked
void commit(Controller& c);
uint8_t appliedGrip();
void progress(uint32_t lastSample);
void startSerial(Controller& c);
void discardInput(uint8_t port=0);
void receive(Controller& c);
void report(const Controller& c);
void reportYaw(const Controller& c,uint32_t now);
void panel(const Controller& c,unsigned page);
void pollImu(Controller& c);
uint32_t challenge();

// Verify the selected clock tree, including the RNG divider. The register
// values cannot measure RC frequency drift against an independent reference.
inline bool clockReady() {
    constexpr uint32_t running=RCC_CR_HSION | RCC_CR_HSIRDY | RCC_CR_PLLON | RCC_CR_PLLRDY;
    constexpr uint32_t pllMask=RCC_PLLCFGR_PLLSRC | RCC_PLLCFGR_PLLM | RCC_PLLCFGR_PLLN |
                               RCC_PLLCFGR_PLLP | RCC_PLLCFGR_PLLQ;
    // HSI / 16 * 336, P=2 (encoded as zero), Q=7.
    constexpr uint32_t pll=RCC_PLLCFGR_PLLSRC_HSI | 16u | (336u << RCC_PLLCFGR_PLLN_Pos) |
                           (7u << RCC_PLLCFGR_PLLQ_Pos);
    constexpr uint32_t busMask=RCC_CFGR_SWS | RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2;
    constexpr uint32_t buses=RCC_CFGR_SWS_PLL | RCC_CFGR_PPRE1_DIV4 | RCC_CFGR_PPRE2_DIV2;
    return (RCC->CR & (running | RCC_CR_HSEON | RCC_CR_CSSON))==running &&
           (RCC->PLLCFGR & pllMask)==pll && (RCC->CFGR & busMask)==buses;
}
} // namespace DriverBoard

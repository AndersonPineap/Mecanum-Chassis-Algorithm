#pragma once
#include "hardware.hpp"

namespace DriverBoard {
constexpr uint32_t channels=TIM_CCER_CC1E|TIM_CCER_CC2E|TIM_CCER_CC3E|TIM_CCER_CC4E;
constexpr uint32_t pvdLine=1u<<16;
constexpr uint32_t btDisconnectMs=40, powerConfirmMs=3;
constexpr uint32_t hardProgressMs=220, cyclesPerMs=168000, hardInterruptCycles=cyclesPerMs*20;

struct Claw {
    uint16_t us=0;
    uint8_t angle=hold;
};

// Shared between output/watch/commit modules; accessed only under PRIMASK or in ISRs.
extern volatile uint32_t pending, lastPoll, lostPorts;
extern volatile bool expired, outputInterrupted;
extern bool btLow, btDown;
extern uint32_t btLowAt, lastCycle, partialCycles;
extern unsigned lateTimerTicks;
extern bool powerLow;
extern uint32_t powerLowAt;
extern Watch watch;
extern Frame applied;
extern Servos pulses;
extern Claw latched;
extern volatile uint32_t lastHal;
extern bool watchdog;
} // namespace DriverBoard

#include "power_state.hpp"

namespace DriverBoard {
volatile uint32_t ms;
uint32_t resetReason;

volatile uint32_t pending, lastPoll, lostPorts;
volatile bool expired, outputInterrupted;
bool btLow=false, btDown=false;
uint32_t btLowAt=0;
bool powerLow=false;
uint32_t powerLowAt=0;
Watch watch;  // only under PRIMASK
Frame applied;
Servos pulses;  // TIM8 preloads. A pending angle is not necessarily on PC8 yet.
Claw latched;
volatile uint32_t lastHal;
uint32_t lastCycle, partialCycles;
unsigned lateTimerTicks;
bool watchdog;
} // namespace DriverBoard

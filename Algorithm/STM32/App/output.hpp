#pragma once
#include "hardware.hpp"

namespace DriverBoard {
void safePins();
void pwm(const Frame& f);
void bridgeOff();
void disableOutputs();
uint32_t servoChannels(const Servos& s);
void writeServos(Servos& s,bool keepLatched);
bool bridgeAgrees(bool beforeEnable=false);
bool servoAgrees();
uint8_t appliedGrip();
} // namespace DriverBoard

#pragma once
#include "hardware.hpp"

namespace DriverBoard {
extern Controller chassis;
extern unsigned page;
extern uint32_t sampled;
void measure();
void button();
void refill();
void startEncoders();
} // namespace DriverBoard

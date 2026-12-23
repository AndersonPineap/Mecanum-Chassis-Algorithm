#pragma once
#include <cstdint>

namespace DriverBoard {
uint32_t hazard();
void watchInit();
void startProtection();
void emergency(uint32_t reason);
void pauseOutputs();
bool powerInterrupted(bool edge=false);
void protect(uint32_t reason);
void linkInterrupted(uint8_t source);
void linkLost(uint8_t source);
} // namespace DriverBoard

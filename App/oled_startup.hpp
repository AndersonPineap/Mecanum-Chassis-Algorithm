#pragma once

#include "connection_screen.hpp"

namespace chassis {

constexpr std::uint32_t oledStartupDurationMs = 2620;
constexpr std::uint32_t oledStartupFrameIntervalMs = 70;

void renderOledStartupFrame(OledFrame& frame, std::uint32_t elapsedMs);

} // namespace chassis

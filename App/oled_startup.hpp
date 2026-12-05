#pragma once

#include "connection_screen.hpp"

namespace chassis {

constexpr std::uint32_t oledStartupIntroMs = 2450;
constexpr std::uint32_t oledStartupFrameIntervalMs = 70;
constexpr std::uint32_t oledStartupFadeMs = 420;

void renderOledStartupFrame(OledFrame& frame, std::uint32_t elapsedMs);
void renderOledLoadingFrame(OledFrame& frame, std::uint32_t spinMs, std::uint32_t fadeMs = 0);

} // namespace chassis

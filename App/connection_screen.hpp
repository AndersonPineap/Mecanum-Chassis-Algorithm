#pragma once

#include <array>
#include <cstdint>

#ifndef CHASSIS_OLED_SHOW_ESP32
#define CHASSIS_OLED_SHOW_ESP32 0
#endif

namespace chassis {

inline constexpr bool oledShowEsp32 = CHASSIS_OLED_SHOW_ESP32 != 0;

struct ConnectionStatus {
    bool hc05Active;
    bool espOnline;
    bool bleConnected;
    bool wifiConnected;

    bool operator==(const ConnectionStatus& other) const
    {
        return hc05Active == other.hc05Active && espOnline == other.espOnline
            && bleConnected == other.bleConnected && wifiConnected == other.wifiConnected;
    }
};

constexpr int oledWidth = 128;
constexpr int oledHeight = 64;
using OledFrame = std::array<std::uint8_t, oledWidth * oledHeight / 8>;

inline void setOledPixel(OledFrame& frame, int x, int y)
{
    if (x >= 0 && x < oledWidth && y >= 0 && y < oledHeight) {
        frame[(y / 8) * oledWidth + x] |= 1u << (y % 8);
    }
}

void renderConnectionScreen(OledFrame& frame, ConnectionStatus status);
void runConnectionDisplay(std::uint32_t now, ConnectionStatus status);

} // namespace chassis

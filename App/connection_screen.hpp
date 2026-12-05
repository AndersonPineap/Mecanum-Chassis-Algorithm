#pragma once

#include <array>
#include <cstdint>
#include <string_view>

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

enum class OledDebugSource { hc05, ble };

struct OledDebugView {
    std::string_view data{};
    OledDebugSource source = OledDebugSource::hc05;
    char direction = 0;
    bool truncated = false;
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

void renderOledDebugScreen(OledFrame& frame, ConnectionStatus status, OledDebugView debug,
                           std::uint32_t now);
void runConnectionDisplay(std::uint32_t now, ConnectionStatus status, OledDebugView debug = {});

} // namespace chassis

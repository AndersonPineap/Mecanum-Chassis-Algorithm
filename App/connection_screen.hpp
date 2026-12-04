#pragma once

#include <array>
#include <cstdint>

namespace chassis {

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

void renderConnectionScreen(OledFrame& frame, ConnectionStatus status);
void runConnectionDisplay(std::uint32_t now, ConnectionStatus status);

} // namespace chassis

#pragma once

#include "chassis_protocol.hpp"

#include <cstdint>
#include <string_view>

namespace wireless {

enum class Link : uint8_t { ble, tcp };

struct Peer {
    Link link;
    uint32_t session;
};

struct Reply {
    char data[24];
    std::size_t size;
};

struct DashboardState {
    bool online = false;
    chassis::Telemetry telemetry{};
    uint32_t rxBytes = 0;
    uint32_t txBytes = 0;
    char lastRx[64]{};
    char lastTx[32]{};
};

void startBridge();
bool submitLine(Peer peer, std::string_view line);
DashboardState dashboardState();
void submitJog(chassis::Jog jog);

bool isBlePeerCurrent(uint32_t session);
bool isTcpPeerCurrent(uint32_t session);
void sendBleReply(uint32_t session, const Reply& reply);
void sendTcpReply(uint32_t session, const Reply& reply);

} // namespace wireless

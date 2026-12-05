#pragma once

#include "chassis_protocol.hpp"

#include <cstdint>
#include <cstddef>
#include <string_view>

namespace wireless {

enum class Link : uint8_t { ble, tcp, web };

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

struct SerialEntry {
    uint32_t id;
    uint32_t ms;
    char direction;
    uint8_t size;
    uint8_t bytes[48];
};

constexpr std::size_t serialPageSize = 12;
struct SerialPage {
    SerialEntry entries[serialPageSize];
    std::size_t count = 0;
    uint32_t skipped = 0;
    bool more = false;
};

void startBridge();
bool submitLine(Peer peer, std::string_view line);
void submitBlePreview(uint32_t session, const uint8_t* bytes, std::size_t size);
DashboardState dashboardState();
void copySerialPage(uint32_t after, SerialPage& page);
void submitJog(chassis::Jog jog);

bool isBlePeerCurrent(uint32_t session);
bool hasBlePeer();
bool isTcpPeerCurrent(uint32_t session);
void sendBleReply(uint32_t session, const Reply& reply);
void sendTcpReply(uint32_t session, const Reply& reply);

} // namespace wireless

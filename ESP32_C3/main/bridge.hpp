#pragma once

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

void startBridge();
bool submitLine(Peer peer, std::string_view line);

bool isBlePeerCurrent(uint32_t session);
bool isTcpPeerCurrent(uint32_t session);
void sendBleReply(uint32_t session, const Reply& reply);
void sendTcpReply(uint32_t session, const Reply& reply);

} // namespace wireless

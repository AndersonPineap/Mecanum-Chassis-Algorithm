#pragma once
#include <array>
#include <cstdint>

namespace DriverBoard {
using Key = std::array<uint8_t,16>;
using Wire = std::array<uint8_t,48>; // includes the trailing 0x00

struct Packet {
    uint8_t op=0, source=0;
    uint32_t sid=0, seq=0, nonce=0, tick=0;
    std::array<uint8_t,16> p{};
};

// Call from the foreground. Reject op 128 (an ACK) in the request handler.
// Only a successful decode replaces the caller's packet.
bool decode(const Wire& frame,uint8_t port,const Key& key,Packet& packet);
Wire encode(const Packet& packet,const Key& key);
uint32_t configCrc(const std::array<uint8_t,16>& config);
} // namespace DriverBoard

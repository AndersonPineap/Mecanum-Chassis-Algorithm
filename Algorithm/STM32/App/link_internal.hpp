#pragma once
#include "hardware.hpp"
#include "wire.hpp"

namespace DriverBoard::link_impl {
struct Port {
    uint8_t rx[256]{};
    volatile uint8_t head=0,tail=0;
    Wire frame{};
    unsigned length=0,parseEpoch=0;
    volatile unsigned epoch=0,rxErrors=0;
    bool discard=false;
    volatile bool resync=false;
    // One producer (foreground), one consumer (TXE interrupt). Publish complete frames only.
    uint8_t tx[512]{};
    volatile uint16_t out=0,in=0;
};
extern Port ports[3];
struct Request { Packet packet; unsigned epoch; };
extern Request batch[12]; // at most (47 bytes carried over + 255 buffered) / 48 per link
bool send(unsigned i,const uint8_t* data,unsigned n);
unsigned collect(unsigned index,unsigned n);
} // namespace DriverBoard::link_impl

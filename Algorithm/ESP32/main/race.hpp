#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace race {
constexpr size_t rawSize = 46, size = 48;
inline uint16_t crc(const uint8_t* p, size_t n) {
    uint16_t c=0xffff;
    while(n--) {
        c ^= uint16_t(*p++)<<8;
        for(int i=0;i<8;i++) c=uint16_t((c<<1)^((c&0x8000)?0x1021:0));
    }
    return c;
}
struct Frame {
    uint8_t raw[rawSize]{};
    uint32_t session() const { uint32_t v; std::memcpy(&v,raw+4,4); return v; }
    bool decode(const uint8_t* data, size_t n, bool status) {
        if(n!=size || data[size-1] || std::memchr(data,0,size-1)) return false;
        size_t i=0, out=0;
        while(i<size-1) {
            unsigned count=data[i++]-1;
            if(i+count>size-1) return false;
            while(count--) raw[out++]=data[i++];
            if(i<size-1) raw[out++]=0;
        }
        return out==rawSize && raw[0]==0xa2 && raw[2]==1 && !raw[3] && session()
            && (status ? raw[1]==128 : raw[1]<=12)
            && crc(raw,44)==(raw[44]|(raw[45]<<8));
    }
};
// Reacquiring a route always requires HELLO. Authorization belongs to the F407.
struct Route {
    uint32_t sid{}, ip{}, at{};
    uint16_t port{};
    bool live(uint32_t now) const { return sid && now-at<1500; }
    bool accept(const Frame& f,uint32_t addr,uint16_t p,uint32_t now) {
        if(live(now)) {
            if(ip!=addr || port!=p || (f.raw[1]!=0 && sid!=f.session())) return false;
        } else if(f.raw[1]!=0) return false;
        *this={f.session(),addr,now,p};
        return true;
    }
};
}

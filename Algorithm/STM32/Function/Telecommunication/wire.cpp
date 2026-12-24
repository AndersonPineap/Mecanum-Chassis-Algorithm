#include "wire.hpp"
#include <cstring>
#include <tinycrypt/hmac.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/utils.h>

namespace DriverBoard {
namespace {
using Raw = std::array<uint8_t,46>;
using Digest = std::array<uint8_t,TC_SHA256_DIGEST_SIZE>;
constexpr uint8_t version=0xa2;
constexpr unsigned tagAt=36, tagSize=8, crcAt=tagAt+tagSize;

void put32(uint8_t* b,uint32_t value) {
    for(unsigned i=0;i<4;i++) b[i]=uint8_t(value>>(8*i));
}
uint32_t get32(const uint8_t* b) {
    return uint32_t(b[0]) | uint32_t(b[1])<<8 | uint32_t(b[2])<<16 | uint32_t(b[3])<<24;
}

// CRC-16/CCITT-FALSE over header, payload and truncated tag.
uint16_t checksum(const Raw& raw) {
    uint16_t crc=0xffff;
    for(unsigned i=0;i<crcAt;i++) {
        crc^=uint16_t(raw[i])<<8;
        for(unsigned bit=0;bit<8;bit++)
            crc=uint16_t((crc<<1) ^ ((crc & 0x8000) ? 0x1021 : 0));
    }
    return crc;
}
bool authenticate(const Raw& raw,const Key& key,Digest& digest) {
    tc_hmac_state_struct ctx;
    return tc_hmac_set_key(&ctx,key.data(),key.size())==TC_CRYPTO_SUCCESS
        && tc_hmac_init(&ctx)==TC_CRYPTO_SUCCESS
        && tc_hmac_update(&ctx,raw.data(),tagAt)==TC_CRYPTO_SUCCESS
        && tc_hmac_final(digest.data(),digest.size(),&ctx)==TC_CRYPTO_SUCCESS;
}

// Below 254 bytes every COBS code marks either a replaced zero or the end.
Wire stuff(const Raw& raw) {
    Wire frame{};
    unsigned code=0;
    for(unsigned i=0;i<raw.size();i++) {
        if(raw[i]) frame[i+1]=raw[i];
        else {
            frame[code]=uint8_t(i+1-code);
            code=i+1;
        }
    }
    frame[code]=uint8_t(frame.size()-1-code);
    return frame;
}
bool unstuff(const Wire& frame,Raw& raw) {
    if(frame.back()!=0 || frame[0]==0) return false;
    unsigned next=frame[0];
    for(unsigned i=1;i<frame.size()-1;i++) {
        if(frame[i]==0) return false;
        if(i==next) {
            raw[i-1]=0;
            next+=frame[i];
        } else raw[i-1]=frame[i];
    }
    return next==frame.size()-1;
}
} // namespace

Wire encode(const Packet& packet,const Key& key) {
    Raw raw{version,packet.op,packet.source,0};
    put32(raw.data()+4,packet.sid);
    put32(raw.data()+8,packet.seq);
    put32(raw.data()+12,packet.nonce);
    put32(raw.data()+16,packet.tick);
    std::memcpy(raw.data()+20,packet.p.data(),packet.p.size());
    Digest digest;
    if(!authenticate(raw,key,digest)) return {}; // invalid frame, never an unsigned packet
    std::memcpy(raw.data()+tagAt,digest.data(),tagSize);
    const auto sum=checksum(raw);
    raw[crcAt]=uint8_t(sum);
    raw[crcAt+1]=uint8_t(sum>>8);
    return stuff(raw);
}

bool decode(const Wire& frame,uint8_t port,const Key& key,Packet& packet) {
    Raw raw;
    if(!unstuff(frame,raw) || raw[0]!=version || (raw[1]>12 && raw[1]!=128)
       || (port!=1 && port!=2) || raw[2]!=port || raw[3]
       || checksum(raw)!=(raw[crcAt] | raw[crcAt+1]<<8)) return false;
    const uint32_t sid=get32(raw.data()+4), seq=get32(raw.data()+8);
    if(!sid || !seq) return false;
    Digest digest;
    if(!authenticate(raw,key,digest) || _compare(digest.data(),raw.data()+tagAt,tagSize)!=0)
        return false;
    packet={raw[1],port,sid,seq,get32(raw.data()+12),get32(raw.data()+16),{}};
    std::memcpy(packet.p.data(),raw.data()+20,packet.p.size());
    return true;
}

uint32_t configCrc(const std::array<uint8_t,16>& config) {
    uint32_t crc=0xffffffff;
    for(auto byte:config) {
        crc^=byte;
        for(unsigned bit=0;bit<8;bit++) crc=(crc>>1) ^ ((crc&1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}
} // namespace DriverBoard

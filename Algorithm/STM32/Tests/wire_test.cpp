#include "wire.hpp"
#include "model/check.hpp"

using namespace DriverBoard;
namespace {
constexpr Key testKey{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};

template<size_t N>
std::array<uint8_t,(N-1)/2> hex(const char (&text)[N]) {
    static_assert(N%2==1);
    const auto digit=[](char c) { return c>='a' ? c-'a'+10 : c-'0'; };
    std::array<uint8_t,(N-1)/2> out{};
    for(size_t i=0;i<out.size();i++) out[i]=uint8_t(16*digit(text[i*2])+digit(text[i*2+1]));
    return out;
}
void vectorCheck(const Packet& packet,const Wire& expected) {
    Packet result;
    CHECK(encode(packet,testKey)==expected);
    CHECK(decode(expected,packet.source,testKey,result));
    CHECK(result.op==packet.op && result.source==packet.source && result.sid==packet.sid);
    CHECK(result.seq==packet.seq && result.nonce==packet.nonce && result.tick==packet.tick);
    CHECK(result.p==packet.p);
    CHECK(!decode(expected,3-packet.source,testKey,result));
    CHECK(!decode(expected,packet.source,Key{},result));
    for(size_t i=0;i<expected.size();i++) {
        Wire corrupt=expected;
        corrupt[i]^=1;
        CHECK(!decode(corrupt,packet.source,testKey,result));
        if(i!=expected.size()-1) {
            corrupt[i]=0;
            CHECK(!decode(corrupt,packet.source,testKey,result));
        }
    }
    CHECK(encode(result,testKey)==expected);
}
} // namespace

int main() {
    // HELLO, CONFIG, INPUT from the DriverBoard V2 handoff.
    constexpr uint32_t sid=0x12345678, nonce=0xaabbccdd;
    const auto config=hex("0100dc05dc0528281e963c734b370000");
    CHECK(configCrc(config)==0xd9e17aca);
    vectorCheck({0,1,sid,1},hex(
        "02a2020106785634120101010101010101010101010101010101010101010101010101010b21afdcf21208f4f886bb00"));
    vectorCheck({2,1,sid,3,nonce,1000,config},hex(
        "04a20201067856341203010107ddccbbaae8030102010ddc05dc0528281e963c734b37010b5cf99c7f9b471f03275f00"));
    vectorCheck({7,2,sid,9,nonce,1250,hex("0aec001e00700100002c010000000000")},hex(
        "04a20702067856341209010107ddccbbaae20401030aec021e03700101032c01010101010bd1266a76c4dc27e5297100"));
    // RemoteTests/car.py references for a status ACK and a zero final CRC byte.
    vectorCheck({128,2,0x9abcdef0,0xffffffff,nonce,0xfffffff0,hex("a2005802ca7ae1d9ff02000000000101")},hex(
        "04a2800212f0debc9affffffffddccbbaaf0ffffffa2095802ca7ae1d9ff020101010d0101744bed2ecfd508a6ea2500"));
    vectorCheck({1,1,1,152,1,1},hex(
        "04a2010102010101029801010201010102010101010101010101010101010101010101010af2e9930e99b42d86830100"));
    // Valid tag and checksum alone do not establish a valid header.
    const Packet invalid[]={{13,1,sid,1},{129,1,sid,1},{1,0,sid,1},{1,3,sid,1},{1,1,0,1},{1,1,sid,0}};
    for(const Packet& p:invalid) {
        Packet result;
        CHECK(!decode(encode(p,testKey),p.source,testKey,result));
    }
}

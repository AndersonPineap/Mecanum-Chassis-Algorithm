#include "../main/race.hpp"
#include <cassert>
#include <cstdio>
int main(){
    const char* s="02a2020106785634120101010101010101010101010101010101010101010101010101010b21afdcf21208f4f886bb00";
    uint8_t bytes[48];
    for(int i=0;i<48;i++) assert(std::sscanf(s+2*i,"%2hhx",&bytes[i])==1);
    race::Frame f{};
    assert(f.decode(bytes,48,false) && f.session()==0x12345678u);
    assert(!f.decode(bytes,48,true));
    race::Route route;
    assert(route.accept(f,1,4073,0xfffffff0));
    f.raw[1]=7;
    assert(route.accept(f,1,4073,10));
    assert(!route.accept(f,2,4073,15));
    assert(!route.accept(f,1,4080,15));
    assert(!route.accept(f,1,4073,1510));
    f.raw[1]=0;
    assert(!route.accept(f,2,4073,409));
    assert(route.accept(f,2,4073,1510));
    for(int i=0;i<48;i++){
        bytes[i]^=1;
        assert(!f.decode(bytes,48,false));
        bytes[i]^=1;
        assert(!f.decode(bytes,i,false));
    }
    puts("PASS race v2 frame, CRC, route, rollover, expiry");
}

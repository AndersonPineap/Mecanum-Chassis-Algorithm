#include "control.hpp"

namespace DriverBoard {
bool Session::fresh(const Packet& p,uint32_t now) const {
    if(!sid || p.sid!=sid || p.nonce!=nonce || p.seq<=seq || now-p.tick>=commandAgeMs)
        return false;
    for(unsigned i=0;i<count;++i) if(ticks[i]==p.tick) return true;
    return false;
}
void Session::remember(uint32_t tick) {
    ticks[head]=tick;
    head=(head+1)%ticks.size();
    if(count<ticks.size()) ++count;
}
} // namespace DriverBoard

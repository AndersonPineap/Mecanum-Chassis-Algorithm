#include "link_internal.hpp"
#include <vehicle_key.hpp>

namespace DriverBoard {
namespace link_impl {
Port ports[3];
Request batch[12];
USART_TypeDef* const devices[]={USART2,UART4,USART3};
constexpr uint32_t errors=USART_SR_ORE|USART_SR_NE|USART_SR_FE|USART_SR_PE;

bool send(unsigned i,const uint8_t* data,unsigned n) {
    auto& p=ports[i];
    uint16_t end=p.in;
    if(n>((p.out-end-1u)&511u)) return false;
    for(unsigned j=0;j<n;++j) { p.tx[end]=data[j]; end=(end+1)&511; }
    Guard lock;
    __DMB();
    p.in=end;
    devices[i]->CR1|=USART_CR1_TXEIE;
    return true;
}
unsigned collect(unsigned index,unsigned n) {
    auto& p=ports[index];
    unsigned epoch;
    uint8_t limit;
    {
        Guard lock;
        epoch=p.epoch;
        limit=p.head;
    }
    if(p.parseEpoch!=epoch) {
        p.length=0;
        p.discard=false;
        p.parseEpoch=epoch;
    }
    for(;;) {
        uint8_t b;
        {
            Guard lock;
            if(p.epoch!=epoch || p.tail==limit) break;
            b=p.rx[p.tail];
            p.tail=uint8_t(p.tail+1);
        }
        if(b) {
            if(p.length<47) p.frame[p.length++]=b;
            else p.discard=true;
        } else {
            if(!p.discard && p.length==47 && n<12 &&
               decode(p.frame,index+1,vehicleKey,batch[n].packet) && batch[n].packet.op<=Release)
                batch[n++].epoch=epoch;
            p.length=0;
            p.discard=false;
        }
    }
    return n;
}
} // namespace link_impl

void startSerial(Controller& c) {
    c.keyed=hasVehicleKey;
    for(unsigned i=0;i<3;++i) {
        auto* u=link_impl::devices[i];
        (void)u->SR; (void)u->DR;
        if(i!=2 && c.keyed) u->CR1|=USART_CR1_RXNEIE;
        else u->CR1&=~USART_CR1_RXNEIE;
    }
}
extern "C" void DriverBoard_SerialIRQ(unsigned index) {
    using namespace link_impl;
    auto& p=ports[index];
    auto* u=devices[index];
    const auto sr=u->SR;
    if(sr & (USART_SR_RXNE|errors)) {
        const auto byte=uint8_t(u->DR);
        if(index!=2 && (u->CR1 & USART_CR1_RXNEIE)) {
            const uint8_t next=uint8_t(p.head+1);
            if((sr & errors) || (!p.resync && next==p.tail)) {
                p.tail=p.head;
                ++p.epoch;
                p.resync=true;
                if(++p.rxErrors>=8) linkLost(index+1);
                else linkInterrupted(index+1);
            } else if(p.resync) {
                if(!byte) p.resync=false;
            } else {
                p.rx[p.head]=byte;
                __DMB();
                p.head=next;
            }
        }
    }
    if((sr & USART_SR_TXE) && (u->CR1 & USART_CR1_TXEIE)) {
        u->DR=p.tx[p.out];
        p.out=(p.out+1)&511;
        if(p.out==p.in) u->CR1&=~USART_CR1_TXEIE;
    }
}
void discardInput(uint8_t port) {
    for(unsigned i=0;i<2;++i) if(!port || port==i+1) {
        auto& p=link_impl::ports[i];
        p.tail=p.head;
        p.length=0;
        p.discard=false;
        ++p.epoch;
    }
}
} // namespace DriverBoard

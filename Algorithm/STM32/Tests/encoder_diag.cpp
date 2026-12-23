#include "encoder_diag.hpp"
#include "tim.h"
#include <string>
#include <cstring>
extern "C" void TIM6_DAC_IRQHandler();
using namespace DriverBoard::ab;

static void setPins(unsigned x) {
    // Construct IDR values independently from the PCB connector table.
    constexpr unsigned pa[]={15,0,0,0,0,0,0,1};
    constexpr unsigned pb[]={0,3,4,5,6,7,0,0};
    GPIOA->IDR=1u<<6;
    GPIOB->IDR=(1u<<8)|(1u<<9)|(1u<<12);
    for(unsigned i=0;i<8;++i) if(x&(1u<<i)) {
        if(pb[i]) GPIOB->IDR|=1u<<pb[i]; else GPIOA->IDR|=1u<<pa[i];
    }
    TIM6_DAC_IRQHandler();
}
static std::string text(unsigned i,bool counts=false) {
    char line[32]{};
    rowText(line,i,snapshot().wheel[i],counts);
    CHECK(std::strlen(line)<=21);
    return line;
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    const std::string test=argv[1];
    setPins(0); start();
    if(test=="still") {
        for(unsigned x=0;x<256;++x) {
            setPins(x); clear(); setPins(x);
            for(unsigned i=0;i<4;++i) {
                const auto w=snapshot().wheel[i];
                CHECK(w.level==((x>>(2*i))&3) && !w.a && !w.b && !w.skipped);
                CHECK(text(i).find("WAIT WAIT WAIT")!=std::string::npos);
            }
        }
    } else if(test=="missing") {
        for(unsigned pos=0;pos<8;++pos) {
            setPins(0); clear();
            for(int j=0;j<16;++j) { setPins(1u<<pos); setPins(0); }
            for(unsigned i=0;i<4;++i) {
                const auto w=snapshot().wheel[i];
                CHECK(w.a==(pos==2*i?32:0) && w.b==(pos==2*i+1?32:0));
                CHECK(text(i).find(i!=pos/2?"WAIT WAIT WAIT":
                    pos%2?"LOST OK   B ONLY":"OK   LOST A ONLY")!=std::string::npos);
            }
        }
    } else if(test=="valid") {
        for(bool rev:{false,true}) {
            clear();
            for(int j=0;j<440;++j) for(unsigned x:{1u,3u,2u,0u})
                setPins((rev && x && x!=3?3-x:x)*0x55u);
            for(unsigned i=0;i<4;++i) {
                const auto w=snapshot().wheel[i];
                CHECK(w.a==880 && w.b==880 && !w.skipped && w.best==255);
                CHECK(text(i).find("OK   OK   AB OK")!=std::string::npos);
                CHECK(text(i,true).find("880    880 00")!=std::string::npos);
            }
        }
    } else if(test=="noisy") {
        setPins(1);setPins(0);
        CHECK(text(0).find("FEW  WAIT WAIT")!=std::string::npos);
        for(int i=0;i<30;i++) { setPins(3);setPins(0); }
        CHECK(snapshot().wheel[0].skipped==60 && text(0).find("CHECK")!=std::string::npos);
        clear();
        for(int i=0;i<30;i++) for(unsigned x:{1u,0u,2u,0u}) setPins(x);
        CHECK(text(0).find("CHECK")!=std::string::npos);
        clear();
        for(int i=0;i<30;i++) for(unsigned x:{1u,3u,2u,0u}) setPins(x);
        for(int i=0;i<20;i++) {setPins(1);setPins(0);}
        CHECK(text(0).find("CHECK")!=std::string::npos);
    } else CHECK(false);
}

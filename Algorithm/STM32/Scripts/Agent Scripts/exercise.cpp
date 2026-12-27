#include "hardware.hpp"
#include "indicators.hpp"
#include "vehicle_key.hpp"
#ifdef CHECK_WIFI_BRIDGE
#include "race.hpp"
#endif
#include <cstdio>
#include <string>
#include <vector>
using namespace DriverBoard;
extern "C" void TIM7_IRQHandler();
extern "C" void PVD_IRQHandler();

namespace DriverBoard {
Controller copy;
unsigned screen;
bool freezeImu;
void pollImu(Controller& state) {
    if(!freezeImu && !(ms%10) && ms!=state.imu.stamp()) state.imu.sample(ms,0,true,state.gyroSign);
}
void panel(const Controller& state,unsigned page) { copy=state; screen=page; }
}
namespace {
bool feedback;
std::vector<Wire> replies[2];
constexpr Payload cfg{1,0,220,5,220,5,40,40,30,150,60,115,75,55};
constexpr Payload move{20,0,0,25,206,45};
constexpr Payload step{10,0,0,25,0,45,1,0,0,100};

void poll() {
    CHECK(!mask);
    ++RNG->DR;
    DriverBoard_Poll();
    for(unsigned i=0;i<3;i++) {
        auto& u=serial[i];
        u.SR=USART_SR_TXE;
        Wire line{};
        unsigned n=0;
        while(u.CR1&USART_CR1_TXEIE) {
            CHECK(n<512);
            DriverBoard_SerialIRQ(i);
            line[n%48]=uint8_t(u.DR);
            if(++n%48==0 && i<2) replies[i].push_back(line);
        }
        if(i<2) CHECK(n%48==0);
    }
    CHECK(!mask);
}
void waitMs(unsigned n,bool progress=true) {
    while(n--) {
        ++halMs;
        DWT->CYCCNT+=168000;
        if(TIM8->CR1 & TIM_CR1_CEN) {
            TIM8->CNT+=1000;
            if(TIM8->CNT>=20000) { TIM8->CNT=0; TIM8->SR|=TIM_SR_UIF; }
        } else TIM8->CNT=0;
        TIM7_IRQHandler();
        if(feedback && !(ms%20)) for(unsigned i=0;i<4;++i) {
            // TIM4 counts rising edges even when the left rear wheel reverses.
            if(i==2) timers[2+i].CNT+=copy.drive[i]!=0;
            else timers[2+i].CNT+=copy.drive[i]>0 ? 3 : copy.drive[i]<0 ? -3 : 0;
        }
        if(progress) poll();
    }
}
void byte(unsigned port,uint8_t b) {
    serial[port].SR=USART_SR_RXNE;
    serial[port].DR=b;
    DriverBoard_SerialIRQ(port);
}
void inject(const Wire& w,unsigned port=0) { for(auto v:w) byte(port,v); }
void off() {
    CHECK(!stby() && !TIM1->BDTR && !TIM1->CCER && !TIM1->CR1);
    CHECK(!TIM1->CCR1 && !TIM1->CCR2 && !TIM1->CCR3 && !TIM1->CCR4 && !(d.IDR&255));
}
void safe() {
    off();
    CHECK(!TIM8->BDTR && !TIM8->CCER && !TIM8->CR1 && !TIM8->CCR1 && !TIM8->CCR2 && !TIM8->CCR3);
}
void loopback() {
    feedback=true;
#ifdef CHECK_WIFI_BRIDGE
    race::Route route;
    race::Frame relay;
#endif
    unsigned elapsed,port;
    char raw[97];
    while(std::scanf("%u %u %96s",&elapsed,&port,raw)==3) {
        CHECK((port==1 || port==2) && elapsed<=600000);
        waitMs(elapsed);
        Wire data{};
        for(unsigned i=0;i<48;++i) {
            unsigned v;
            CHECK(std::sscanf(raw+2*i,"%2x",&v)==1);
            data[i]=uint8_t(v);
        }
        auto& out=replies[port-1];
        out.clear();
#ifdef CHECK_WIFI_BRIDGE
        if(port==1) {
            CHECK(relay.decode(data.data(),data.size(),false));
            CHECK(route.accept(relay,1,4073,ms));
        }
#endif
        inject(data,port-1); poll();
#ifdef CHECK_WIFI_BRIDGE
        if(port==1 && !out.empty()) {
            CHECK(relay.decode(out.front().data(),out.front().size(),true));
            CHECK(relay.session()==route.sid && route.live(ms));
        }
#endif
        if(out.empty()) std::printf("-");
        else for(auto v:out.front()) std::printf("%02x",unsigned(v));
        std::puts("");
        std::fflush(stdout);
    }
}
struct Client {
    uint8_t port=0;
    uint32_t sid=123,seq=0;
    Packet ack{};
    Wire frame(Op op,Payload p={}) {
        return encode({op,uint8_t(port+1),sid,++seq,op==Hello?0:ack.nonce,
                       op==Hello?0:ack.tick,p},vehicleKey);
    }
    void send(Op op,Payload p={},Result result=Ok) {
        replies[port].clear();
        inject(frame(op,p),port);
        poll();
        CHECK(replies[port].size()==1);
        CHECK(decode(replies[port].front(),port+1,vehicleKey,ack));
        CHECK(ack.op==128 && ack.sid==sid && ack.seq==seq && ack.nonce && ack.tick==ms);
        CHECK(ack.p[13]==result && ack.p[14]==1);
    }
    void sync() {
        send(Hello); CHECK(!(ack.p[0]&128));
        send(Poll); CHECK(ack.p[0]&128);
        send(Config,cfg); CHECK((ack.p[0]&32) && ack.p[15]==1);
    }
};
void raceCase(Client& app,const std::string& test) {
    app.send(Begin);
    app.send(Unlock);
    safe();
    if(test=="manual" || test=="reordered_manual") {
        Wire timed{},manual{};
        if(test=="manual") timed=app.frame(Input,step);
        manual=app.frame(Input,{0,0,0,0,20,hold});
        if(test=="reordered_manual") timed=app.frame(Input,step);
        inject(timed); inject(manual);
        poll();
        CHECK(!copy.step.id() && !TIM8->CCR1 && TIM8->CCR2==1420 && !TIM8->CCR3);
        return;
    }
    if(test=="action") {
        app.send(Input,step);
        CHECK(TIM8->CCR1==1400 && TIM8->CCR3==1000);
        waitMs(60); app.send(Input,step);
        waitMs(39); CHECK(TIM8->CCR1==1400);
        waitMs(1,false); CHECK(TIM8->CCR1==1500 && TIM8->CCR3==1000 && stby());
        app.send(Input,step); CHECK((app.ack.p[0]&8) && TIM8->CCR1==1500);
        return;
    }
    if(test=="diagonal") {
        app.send(Input,{20,20,0,0,0,hold});
        waitMs(20);
        CHECK(stby() && (d.IDR&255)==0x7d);
        CHECK(TIM1->CCR1 && !TIM1->CCR2 && !TIM1->CCR3 && TIM1->CCR4);
        app.send(Input,{0,0,0,0,0,hold}); safe();
        return;
    }
    app.send(Input,move);
    CHECK(TIM8->CCR1==1400 && TIM8->CCR2==1700 && TIM8->CCR3==1000);
    CHECK(TIM8->CCER==0x111 && TIM8->BDTR==TIM_BDTR_MOE);
    waitMs(20); CHECK(stby() && d.IDR==0x55 && TIM1->CCR1>0);
    if(test=="reordered_stop") {
        const auto stop=app.frame(Stop);
        inject(app.frame(Input,step)); inject(stop); poll();
        CHECK(!copy.unlocked && replies[0].size()==3);
    } else if(test.rfind("grip_",0)==0) {
        app.send(Input,{0,0,0,0,0,135});
        CHECK(TIM8->CCR3==2000 && app.ack.p[8]==45);
        waitMs(10);
        if(test=="grip_loss") {
            USART2->SR=USART_SR_ORE; DriverBoard_SerialIRQ(0); poll();
            CHECK(copy.owner && !copy.unlocked);
            off(); CHECK(TIM8->CCR3==1000);
            return;
        } else if(test=="grip_hold") {
            app.send(Input,{0,0,0,0,0,hold});
            CHECK(app.ack.p[8]==45);
        } else {
            if(test=="grip_latched") waitMs(10);
            app.send(Stop);
            if(test=="grip_latched") {
                CHECK(TIM8->CCR3==2000 && app.ack.p[8]==135);
                return;
            }
            CHECK(app.ack.p[8]==45);
        }
        waitMs(30); CHECK(copy.servos.grip==45);
    } else if(test=="drive" || test=="stop") {
        app.send(Stop);
        CHECK(!(app.ack.p[0]&3) && app.ack.p[8]==45 && copy.race && copy.owner==1);
        waitMs(60); app.send(Poll); CHECK(app.ack.p[0]&2);
    } else if(test=="lease") {
        waitMs(130); app.send(Poll);
        waitMs(leaseMs-151); CHECK(stby());
        waitMs(1,false); off(); poll();
        CHECK(copy.owner && !copy.unlocked && copy.race && !copy.faults);
        off(); CHECK(TIM8->CCR1==1500 && TIM8->CCR2==1500 && TIM8->CCR3==1000); return;
    } else if(test=="stale_imu") {
        freezeImu=true;
        waitMs(ImuSensor::timeoutMs-1); CHECK(stby());
        waitMs(1,false); off(); poll(); CHECK(TIM8->CCR3==1000 && !copy.faults && copy.race && copy.owner);
        waitMs(ImuSensor::confirmedMs-ImuSensor::timeoutMs);
        safe(); CHECK(copy.faults&Imu); return;
    } else if(test=="misread") {
        TIM8->CCR2=1500; waitMs(1,false); safe(); poll();
        CHECK((copy.faults&Servo) && !copy.race && copy.servos.grip==hold); return;
    } else if(test=="fault") {
        PWR->CSR=PWR_CSR_PVDO; PVD_IRQHandler(); safe(); poll(); CHECK(!copy.faults);
        waitMs(3); safe(); CHECK(copy.first==Power && !copy.race); return;
    } else if(test=="dual") {
        Client other{1,234};
        other.send(Hello); other.send(Poll,{},Occupied);
        inject(app.frame(Input,{20,0,0,100,0,135}));
        inject(other.frame(Stop),1); poll();
        CHECK(!copy.unlocked && copy.owner==1 && copy.race);
    } else if(test=="alias") {
        const auto old=app.frame(Release);
        app.send(Release); waitMs(60);
        Client other{1,999}; other.send(Hello); other.send(Poll); other.send(Unlock); other.send(Input,move);
        waitMs(20); inject(old); poll(); CHECK(stby() && copy.owner==2);
        other.send(Stop);
    } else CHECK(false);
    off();
    CHECK(TIM8->CCR1==1500 && TIM8->CCR2==1500 && TIM8->CCR3==1000);
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    const std::string test=argv[1];
    c.IDR=test=="service" ? 0 : PAGE_Pin;
    e.IDR=BT_STATE_Pin;
    // HSI and PLL ready. HSE stays off for the entire boot.
    RCC->CR=0x03000083;
    RCC->PLLCFGR=0x27005410;
    RCC->CFGR=0x940a;
    RCC->CSR=RCC_CSR_PORRSTF;
    RNG->SR=RNG_SR_DRDY;
    a.MODER=0x28000000;
    TIM8->PSC=167; TIM8->ARR=19999; TIM8->CCMR2=0x68;
    if(test=="watchdog") RCC->CSR=RCC_CSR_IWDGRSTF;
    DriverBoard_EarlySafe(); safe(); CHECK((a.MODER&0x3c000000)==0x28000000);
    if(test=="wrong_source") RCC->PLLCFGR|=RCC_PLLCFGR_PLLSRC;
    DriverBoard_Init();
    if(test=="watchdog") {
        waitMs(1200); safe();
        CHECK(!opens && copy.faults==Reset && IWDG->KR==0xaaaa && TIM7->CR1);
        return 0;
    }
    if(test=="wrong_source") {
        RCC->PLLCFGR&=~RCC_PLLCFGR_PLLSRC;
        poll(); CHECK(!opens && (copy.faults&Clock)); safe(); return 0;
    }
    waitMs(1200);
    safe();
    if(test=="usb") {
        CHECK(!(USART3->CR1 & USART_CR1_RXNEIE));
        auto sendUsb=[](const char* text){while(*text) byte(2,*text++);};
        sendUsb("DriverBoard,US");
        USART3->SR=USART_SR_ORE; DriverBoard_SerialIRQ(2);
        sendUsb("B\n");
        sendUsb("DriverBoard,USB\n");
        waitMs(2000);
        CHECK(!copy.owner && !copy.faults && !copy.unlocked && !opens);
        safe(); return 0;
    }
    if(test=="loopback") { loopback(); return 0; }
    if(test=="service" || test=="boot") {
        CHECK(!opens && !copy.faults && !copy.race && IWDG->KR==0xaaaa);
        CHECK(screen==unsigned(test=="service"));
        return 0;
    }
    Client app;
    if(test=="missing") {
        inject(app.frame(Hello)); poll();
        CHECK(!copy.keyed && replies[0].empty() && !copy.owner); safe(); return 0;
    }
    if(test=="partial") {
        auto frame=app.frame(Hello);
        for(unsigned i=0;i<24;++i) byte(0,frame[i]);
        poll(); CHECK(replies[0].empty());
        for(unsigned i=24;i<48;++i) byte(0,frame[i]);
        poll(); CHECK(replies[0].size()==1);
        return 0;
    }
    if(test=="protocol") {
        byte(0,1); inject(app.frame(Hello)); poll();
        inject(app.frame(Hello),1); inject(app.frame(Hello),2); poll();
        auto bad=app.frame(Hello); bad[10]^=1; inject(bad); poll();
        CHECK(replies[0].empty() && replies[1].empty());
    }
    app.sync(); safe();
    if(test=="protocol") return 0;
    raceCase(app,test);
    return 0;
}

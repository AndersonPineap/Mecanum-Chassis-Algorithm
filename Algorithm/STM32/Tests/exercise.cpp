#include "hardware.hpp"
#include "indicators.hpp"
#include "vehicle_key.hpp"
#ifdef CHECK_WIFI_BRIDGE
#include "race.hpp"
#endif
#include <string>
#include <vector>
#ifdef DRIVERBOARD_ENCODER_AB
#include "encoder_diag.hpp"
#include "tim.h"
extern "C" void TIM6_DAC_IRQHandler();
#elif defined(DRIVERBOARD_MONITOR_LB)
#include "lb_monitor.hpp"
#endif
#if defined(DRIVERBOARD_ENCODER_AB) || defined(DRIVERBOARD_MONITOR_LB)
static std::string diagnostics;
#endif
#include <cstdio>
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
constexpr Payload jog{4,2};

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
#if defined(DRIVERBOARD_ENCODER_AB) || defined(DRIVERBOARD_MONITOR_LB)
            if(i==2) diagnostics+=char(u.DR);
#endif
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
        if(feedback && !(ms%20)) for(unsigned i=0;i<4;++i)
            timers[2+i].CNT+=copy.drive[i]>0 ? 3 : copy.drive[i]<0 ? -3 : 0;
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
        CHECK(ack.p[13]==result && ack.p[14]==DRIVERBOARD_MODE);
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
    failEncoder=test=="encoder";
    if(test=="debug") CoreDebug->DHCSR=1;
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
#ifdef DRIVERBOARD_PULSE
    if(test=="held") c.IDR=0;
    waitMs(2200); safe();
    if(test=="held") { CHECK(!opens); return 0; }
    CHECK(!copy.faults && !copy.keyed && !copy.outputsApproved);
    const unsigned wheel=test=="rf"?2:test=="lb"?3:test=="rb"?4:1;
    for(unsigned n=0;n<wheel;n++) {
        c.IDR=0; waitMs(100); c.IDR=PAGE_Pin; waitMs(400); safe();
    }
    if(test=="idle") {
        waitMs(10500); c.IDR=0; waitMs(1600); safe(); CHECK(!opens); return 0;
    }
#ifdef DRIVERBOARD_DEADZONE
    const unsigned initialDuty[]={7,5,6,4};
    unsigned expectedDuty=initialDuty[wheel-1];
    CHECK(pulseInfo().target==expectedDuty);
    if(test=="adjust") {
        c.IDR=0; waitMs(700); c.IDR=PAGE_Pin; waitMs(400); safe();
        CHECK(pulseInfo().target==++expectedDuty);
    }
#else
    constexpr unsigned expectedDuty=1;
#endif
    c.IDR=0; waitMs(1200); safe(); waitMs(1);
    CHECK(stby() && opens==1 && !TIM8->CCER && pulseInfo().duty==expectedDuty);
    const uint32_t pwm[]={TIM1->CCR1,TIM1->CCR2,TIM1->CCR3,TIM1->CCR4};
    for(unsigned n=0;n<4;++n) CHECK(pwm[n]==(n+1==wheel?84u*expectedDuty:0u));
    if(test=="release") { c.IDR=PAGE_Pin; waitMs(1,false); }
    else if(test=="pvd") PVD_IRQHandler();
    else if(test=="stale") { freezeImu=true; waitMs(ImuSensor::timeoutMs+1); }
    else if(test=="stalled") waitMs(foregroundMs+1,false);
    else {
#ifdef DRIVERBOARD_DEADZONE
        waitMs(pulseDurationMs-1);
        CHECK(stby() && pulseInfo().duty==expectedDuty);
        CHECK(diagnostics.find(",RUN,"+std::to_string(expectedDuty)+",1,")!=std::string::npos);
        waitMs(1,false);
#else
        for(unsigned elapsed=1;elapsed<=152;elapsed++) {
            waitMs(1);
            const unsigned pct=1+elapsed/8;
            CHECK(stby() && pulseInfo().duty==pct && !TIM8->CCER);
            const uint32_t live[]={TIM1->CCR1,TIM1->CCR2,TIM1->CCR3,TIM1->CCR4};
            for(unsigned n=0;n<4;n++) CHECK(live[n]==(n+1==wheel?84u*pct:0u));
        }
        CHECK(diagnostics.find(",RUN,20,1,")!=std::string::npos);
        if(test=="peak_release") { c.IDR=PAGE_Pin; waitMs(1,false); }
        else {
            waitMs(7,test!="peak_stall");
            CHECK(stby() && pulseInfo().duty==20);
            waitMs(1,false);
        }
#endif
    }
    safe(); waitMs(1500); c.IDR=PAGE_Pin; waitMs(500); c.IDR=0; waitMs(1600);
    CHECK(opens==1); safe(); return 0;
#endif
    waitMs(1200);
    safe();
#ifdef DRIVERBOARD_MONITOR_LB
#ifdef DRIVERBOARD_PREVIEW
    if(test=="sw2") {
        auto& v=lb::preview;
        for(unsigned i=1;i<=4;i++) {
            c.IDR=0; waitMs(90); c.IDR=PAGE_Pin; waitMs(90);
            CHECK(v.wheel==i%4 && !v.percent && !opens); safe();
        }
        c.IDR=0; waitMs(1450); CHECK(v.percent==15 && !opens); safe();
        c.IDR=PAGE_Pin; waitMs(1); CHECK(!v.percent); waitMs(100);
        c.IDR=0; waitMs(2500); CHECK(!v.percent && v.phase==lb::Preview::Release);
        CHECK(!copy.outputsApproved && !opens && diagnostics.find("LF,SIM,15,0")!=std::string::npos);
        safe(); return 0;
    }
#endif
    if(test!="missing") {
        auto& lb4=timers[4];
        CHECK(!copy.keyed && !copy.outputsApproved && !opens && !screen);
        CHECK(lb4.SMCR==0x67 && lb4.CCMR1==0x6101 && lb4.CCER==16 && lb4.ARR==65535);
        CHECK(timers[2].CCER==17 && timers[3].CCER==17 && timers[5].CCER==17);
        CHECK(copy.tuning.counts==Wheels{1664,1664,443,1664});
        CHECK(diagnostics.find("LB_B,100,1,443,0,0,0,0\n")!=std::string::npos);
        CHECK(!copy.faults && !copy.rpm[2] && !copy.counter[2]);
        auto add=[&](unsigned rising){
            lb4.CNT=(lb4.CNT+rising)&65535;
            waitMs(20);
            safe(); CHECK(!opens);
        };
        if(test=="speed") {
            for(int n=0;n<50;n++) add(n<6 || n==45?8:9);
            CHECK(copy.counter[2]==443 && copy.rpm[2]==60 && lb::meter.rpm10==603);
            CHECK(diagnostics.find("LB_B,2200,1,443,443,443,603,609\n")!=std::string::npos);
            waitMs(200); CHECK(!copy.rpm[2] && lb::meter.peak10==609);
            // Reverse hand rotation supplies the same positive pulse count.
            for(int n=0;n<50;n++) add(n<6 || n==45?8:9);
            CHECK(copy.counter[2]==886 && copy.rpm[2]==60 && !copy.still);
        } else if(test=="wrap") {
            for(unsigned i=0;i<656;i++) add(100);
            CHECK(lb4.CNT==64 && copy.counter[2]==65600 && copy.rpm[2]==677);
        } else if(test=="jump") {
            add(130); CHECK(!copy.faults && !copy.counter[2]);
            add(130); CHECK(!copy.faults && !copy.counter[2]);
            add(130); CHECK(copy.first==Encoder && !copy.counter[2] && !copy.rpm[2]);
        } else if(test=="clock_input") {
            lb4.SMCR=3;
            add(2); CHECK(copy.first==Init && !copy.counter[2]);
        } else if(test=="clear") {
            add(10); waitMs(300);
            c.IDR=0; waitMs(80); c.IDR=PAGE_Pin; waitMs(80);
            CHECK(screen==1 && lb::meter.peak10);
            c.IDR=0; waitMs(2150); c.IDR=PAGE_Pin; waitMs(90);
            CHECK(screen==0 && lb::meter.session==2 && !lb::meter.peak10);
            CHECK(lb::meter.base[2]==10 && copy.counter[2]==10);
            add(1); waitMs(100);
            CHECK(copy.counter[2]==11 && diagnostics.find(",2,443,11,1,")!=std::string::npos);
        } else if(test=="mixed") {
            timers[2].CNT=uint32_t(-8); timers[3].CNT=65526; timers[5].CNT=13; add(4);
            CHECK(copy.rpm==Wheels{-14,-18,3,23});
            CHECK(copy.counter[0]==uint32_t(-8) && copy.counter[1]==uint32_t(-10));
            CHECK(copy.counter[2]==4 && copy.counter[3]==13);
            CHECK(!lb::meter.base[2]);
        } else if(test=="slow") {
            add(1); CHECK(!copy.still && lb::meter.rpm10==7);
            waitMs(180); CHECK(lb::meter.rpm10==7);
            waitMs(20); CHECK(!lb::meter.rpm10);
            lb::Readout m;
            for(int i=0;i<10;i++) m.update(11,25);
            CHECK(m.rpm10==596);
        } else CHECK(false);
        if(test!="jump" && test!="clock_input") CHECK(!copy.faults);
        CHECK(!opens && !copy.outputsApproved && !copy.unlocked);
        safe(); return 0;
    }
#endif
#ifdef DRIVERBOARD_ENCODER_AB
    if(test=="ab") {
        CHECK(!copy.keyed && !copy.outputsApproved && !opens && !screen);
        CHECK(TIM6->PSC==83 && TIM6->ARR==49 && TIM6->CR1==1);
        CHECK(diagnostics.find("AB,100,1,LF,0,0,0,0,0,0,WAIT\n")!=std::string::npos);
        CHECK(diagnostics.find("V2,MONITOR,")!=std::string::npos);
        CHECK(diagnostics.find("POST,")==std::string::npos);
        CHECK(diagnostics.find("CAL,DriverBoard,")!=std::string::npos);
        for(int n=0;n<40;n++) { GPIOB->IDR^=1u<<6; TIM6_DAC_IRQHandler(); }
        waitMs(400);
        CHECK(diagnostics.find("LB,0,0,40,0,0,1,A_ONLY\n")!=std::string::npos);
        c.IDR=0; waitMs(80); c.IDR=PAGE_Pin; waitMs(80);
        CHECK(screen==1 && ab::snapshot().wheel[2].a==40);
        c.IDR=0; waitMs(2100); c.IDR=PAGE_Pin; waitMs(80);
        CHECK(screen==0 && ab::snapshot().session==2 && !ab::snapshot().wheel[2].a);
        CHECK(!opens && !copy.faults && !copy.outputsApproved && !copy.unlocked);
        safe(); return 0;
    }
#endif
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
        CHECK(!opens && !copy.faults && !copy.bench && !copy.race && IWDG->KR==0xaaaa);
        CHECK(screen==unsigned(test=="service"));
        return 0;
    }
    Client app{uint8_t(test=="bt")};
    if(test=="missing") {
        inject(app.frame(Hello)); poll();
        CHECK(!copy.keyed && replies[0].empty() && !copy.owner); safe(); return 0;
    }
    if(test=="encoder") { CHECK(copy.faults&Init); safe(); return 0; }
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
    if(test=="inhibit") {
        app.send(Begin,{},WrongMode); app.send(Bench,{},WrongMode);
        app.send(Trial,{1,10},WrongMode); app.send(Jog,jog,WrongMode);
        safe(); CHECK(!opens); return 0;
    }
    if(test=="debug") { app.send(Bench,{},Denied); CHECK(!IWDG->KR); safe(); return 0; }
    if(DRIVERBOARD_MODE==1) { raceCase(app,test); return 0; }
    if(test=="trial") {
        app.send(Trial,{2,30}); CHECK(TIM8->CCER==16 && TIM8->CCR2==1380);
        for(int i=0;i<9;++i) {waitMs(100); app.send(Trial,{2,30});}
        waitMs(99); CHECK(TIM8->CCR2==1380);
        waitMs(1,false); off(); poll(); CHECK(TIM8->CCR2==1500 && copy.owner && !copy.busy()); return 0;
    }
    app.send(Bench);
    if(test=="arm") {
        inject(app.frame(Jog,jog)); inject(app.frame(Stop)); inject(app.frame(Jog,jog));
        poll(); waitMs(30); safe(); CHECK(!opens && !copy.busy()); return 0;
    }
    if(test=="pvd_pending") {
        EXTI->PR.bits=1u<<16;
        inject(app.frame(Jog,jog)); poll(); safe(); CHECK(!opens && !copy.faults); waitMs(3); CHECK(!opens && (copy.faults&Power)); return 0;
    }
    app.send(Jog,jog);
    waitMs(20);
    CHECK(opens==1 && stby() && (d.IDR&255)==0xf7 && TIM1->CCR2==84);
    if(test=="fatal") {
        try { DriverBoard_Fatal(); } catch(const Parked&) { safe(); CHECK(mask && opens==1); return 0; }
        return 1;
    } else if(test=="systick") {
        IWDG->KR=0;
        for(int i=0;i<221;++i) {DWT->CYCCNT+=168000;TIM7_IRQHandler();poll();}
        CHECK(!IWDG->KR && (copy.faults&Deadline));
    } else if(test=="timer") {
        IWDG->KR=0; for(int i=0;i<221;++i) { ++halMs; poll(); }
        CHECK(!IWDG->KR && (copy.faults&Deadline));
    } else if(test=="clock" || test=="hsi" || test=="pll_source" ||
              test=="pll_divider" || test=="bus_divider" || test=="switch") {
        if(test=="clock") RCC->CR&=~RCC_CR_PLLRDY;
        if(test=="hsi") RCC->CR&=~RCC_CR_HSIRDY;
        if(test=="pll_source") RCC->PLLCFGR|=RCC_PLLCFGR_PLLSRC;
        if(test=="pll_divider") RCC->PLLCFGR^=1u;
        if(test=="bus_divider") RCC->CFGR&=~RCC_CFGR_PPRE1;
        if(test=="switch") RCC->CFGR&=~RCC_CFGR_SWS;
        waitMs(1,false); safe(); poll(); CHECK(copy.faults&Clock);
    } else if(test=="stop") {
        for(char ch:std::string("STOP\n")) byte(2,ch);
        poll(); CHECK(stby()); app.send(Stop); CHECK(copy.bench && !copy.busy());
    } else if(test=="other_port") {
        UART4->SR=USART_SR_ORE; DriverBoard_SerialIRQ(1); poll();
        CHECK(stby() && copy.owner==1); app.send(Stop);
    } else if(test=="overflow") {
        for(unsigned i=0;i<270;++i) byte(0,'x');
        safe(); poll(); CHECK(copy.owner && copy.bench && !copy.busy());
        byte(0,0); app.send(Poll);
        for(int i=0;i<8;++i) {
            USART2->SR=USART_SR_FE; DriverBoard_SerialIRQ(0);
        }
        poll(); CHECK(!copy.owner && !copy.bench);
    } else if(test=="timeout") {
        waitMs(leaseMs-21); CHECK(stby()); waitMs(1,false); safe(); poll(); CHECK(copy.owner && copy.bench && !copy.busy());
    } else if(test=="deadline") {
        waitMs(foregroundMs-1,false); CHECK(stby()); waitMs(1,false); safe();
        waitMs(220-foregroundMs,false); safe(); poll(); CHECK(copy.faults&Deadline);
    } else if(test=="timer_jitter") {
        for(unsigned i=0;i<3;++i) {
            ++halMs;
            DWT->CYCCNT+=168000u*11;
            const uint32_t before=ms;
            TIM7_IRQHandler();
            CHECK(ms-before==11);
            safe();
            poll();
            CHECK(bool(copy.faults&Deadline)==(i==2));
        }
    } else if(test=="pvd") {
        PWR->CSR=PWR_CSR_PVDO; PVD_IRQHandler(); safe(); poll(); CHECK(!copy.faults);
        waitMs(3); CHECK(copy.faults&Power);
        PWR->CSR=0; waitMs(600); CHECK(!copy.bench && !copy.unlocked);
    } else if(test=="button" || test=="jog") {
        feedback=true;
        c.IDR=0;
        for(unsigned i=0;i<29;++i) {waitMs(100); app.send(Jog,jog);}
        CHECK(screen==1 && stby() && TIM1->CCR2==15*84);
        waitMs(79); CHECK(stby()); waitMs(1,false); safe(); poll(); CHECK(copy.owner && copy.bench && !copy.busy());
    } else if(test=="pins") {
        d.IDR=0; poll(); safe(); poll(); CHECK(copy.faults&Pins);
    } else if(test=="blocked") {
        for(int i=0;i<19;++i) {waitMs(80);app.send(Jog,jog);}
        waitMs(220); CHECK(copy.faults&Encoder);
    } else if(test=="bt") {
        e.IDR=0; waitMs(1,false); safe(); poll(); CHECK(copy.owner==2 && copy.bench);
        e.IDR=BT_STATE_Pin; waitMs(10); app.send(Poll);
        CHECK(copy.owner==2 && !copy.busy()); safe();
        e.IDR=0; waitMs(41); CHECK(!copy.owner && !copy.bench);
    } else if(test=="rng") {
        RNG->SR=RNG_SR_SECS; poll(); CHECK(stby() && !copy.faults && !challenge());
        RNG->SR=RNG_SR_DRDY;
        app.send(Poll);
        CHECK(stby() && !copy.faults);
        app.send(Stop);
    } else CHECK(false);
    CHECK(opens==1); safe();
}

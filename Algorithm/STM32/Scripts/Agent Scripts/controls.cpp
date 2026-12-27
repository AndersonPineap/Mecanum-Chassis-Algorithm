#include "control.hpp"
#include "synthetic.hpp"
#include "model/check.hpp"

using namespace DriverBoard;
namespace {
using Pulses=std::array<uint16_t,3>;
constexpr Payload profile{1,0,220,5,220,5,40,40,30,150,60,115,75,55};
constexpr Payload manual{10,0,0,25,0,45};
constexpr Payload action{10,0,0,25,0,45,1,0,0,150};

// Authentication is covered in wire_test. Here the client may echo only a tick
// received in an actual ACK, including when the controller clock wraps to zero.
struct Phone {
    uint8_t port=1;
    uint32_t sid=123,seq=0;
    Packet ack{};
    Packet make(Op op,Payload p={}) {
        return {op,port,sid,++seq,op==Hello?0:ack.nonce,op==Hello?0:ack.tick,p};
    }
};

struct Rig {
    Controller c;
    Phone app;
    uint32_t now,elapsed=0,random=0x1234;
    explicit Rig(uint32_t start=1000) : now(start) {
        c.keyed=c.outputsApproved=true;
        c.tuning=syntheticTuning();
        c.still=stationaryMs;
        for(int i=ImuSensor::zeroSamples-1;i>=0;--i) c.imu.sample(now-10*i,0,true,-1);
        CHECK(c.imu.ready(now));
    }
    void advance(unsigned ms) {
        while(ms--) {
            ++now;
            ++elapsed;
            if(elapsed%10==0) c.imu.sample(now,0,true,-1);
            if(elapsed%20==0) {
                Wheels inc{};
                for(unsigned i=0;i<4;i++) inc[i]=c.drive[i]>0?3:c.drive[i]<0?-3:0;
                c.measure(inc,20,now);
            }
            c.tick(now);
        }
    }
    Payload exchange(Phone& phone,Op op,Payload p={},Result expected=Ok) {
        const auto q=phone.make(op,p);
        Packet& a=phone.ack;
        const bool accepted=c.handle(q,now,++random,a);
        if(!accepted) std::fprintf(stderr,"discarded op=%u now=%lu tick=%lu owner=%u\n",
                                  unsigned(op),(unsigned long)now,(unsigned long)q.tick,unsigned(c.owner));
        CHECK(accepted);
        CHECK(a.op==128 && a.source==q.source && a.sid==q.sid && a.seq==q.seq);
        CHECK(a.tick==now && a.nonce && (op==Hello || a.nonce==q.nonce));
        CHECK(a.p[14]==1);
        if(a.p[13]!=expected)
            std::fprintf(stderr,"op=%u now=%lu result=%u expected=%u\n",unsigned(op),
                         (unsigned long)now,unsigned(a.p[13]),unsigned(expected));
        CHECK(a.p[13]==expected);
        return a.p;
    }
    Payload send(Op op,Payload p={},Result expected=Ok) { return exchange(app,op,p,expected); }
    void drop(Packet q) {
        Packet ignored;
        CHECK(!c.handle(q,now,++random,ignored));
    }
    void sync(Payload p=profile) { send(Hello); send(Poll); send(Config,p); }
    void arm(Payload p=profile) { sync(p); send(Begin); send(Unlock); }
    void keep(unsigned ms,Op op=Poll,Payload p={}) {
        CHECK(ms%100==0);
        while(ms) { advance(100); send(op,p); ms-=100; }
    }
};

void handshake() {
    Rig r;
    Packet ack;
    auto q=r.app.make(Hello);
    r.c.keyed=false;
    r.drop(q);
    r.c.keyed=true;
    CHECK(!r.c.handle(q,r.now,0,ack));
    r.drop({Hello,1,q.sid,q.seq,1});
    r.drop({Hello,1,q.sid,q.seq,0,1});
    r.drop({Hello,1,q.sid,q.seq,0,0,{1}});
    auto p=r.send(Hello);
    CHECK(!r.c.owner && p[0]==2 && p[9]==0 && p[8]==hold && !p[15]);
    const uint32_t nonce=r.app.ack.nonce;
    r.send(Hello);
    CHECK(nonce==r.app.ack.nonce);
    r.send(Config,profile,Occupied);
    r.send(Poll,{1},Range);
    CHECK(!r.c.owner);
    p=r.send(Poll);
    CHECK(p[0]==0x82 && p[9]==1 && !word(p,2));
    r.send(Begin,{},BadConfig);
    p=r.send(Config,profile);
    CHECK(p[0]==0xa2 && p[15]==1 && word(p,4)==0x7aca && word(p,6)==0xd9e1);
    r.send(Unlock,{},Denied);
    p=r.send(Begin);
    CHECK(!(p[0]&1) && word(p,2)==600);
    r.send(Begin,{},Denied);
    r.send(Input,manual,Denied);
    p=r.send(Unlock);
    CHECK((p[0]&1) && r.c.drive==Wheels{} && r.c.servos.us==Pulses{});
    r.send(Config,profile,Denied);
    r.send(Input,manual);
    r.advance(20);
    CHECK(r.c.drive[0]>0);
    p=r.send(Stop);
    CHECK(p[0]==0xa0 && p[8]==45 && word(p,2)==600 && r.c.drive==Wheels{});
    r.send(Unlock,{},Denied);
    r.advance(60);
    r.send(End);
    CHECK(!r.c.race && r.c.lockedStill());
}

void freshness() {
    Rig r;
    r.send(Hello);
    auto q=r.app.make(Poll);
    r.advance(10);
    auto bad=q;
    bad.tick++; // recent but never issued
    r.drop(bad);
    bad.tick=r.now+1;
    r.drop(bad);
    bad=q; bad.nonce++;
    r.drop(bad);
    bad=q; bad.source=2;
    r.drop(bad);
    r.advance(209);
    CHECK(r.c.handle(q,r.now,0,r.app.ack));
    r.drop(q);
    bad=r.app.make(Poll); bad.tick=q.tick;
    r.advance(1);
    r.drop(bad); // exactly 220 ms
    r.app.seq+=100;
    r.send(Poll);
    for(int i=0;i<32;++i) { r.advance(1); r.send(Poll); }
    bad=r.app.make(Poll); bad.tick=r.now-32;
    r.drop(bad); // no longer in tick history
    r.app.seq=UINT32_MAX-1;
    r.send(Poll);
    r.drop(r.app.make(Poll));
    r.drop(r.app.make(Poll)); // sequence wrap

    Rig idle;
    idle.send(Hello);
    idle.advance(200);
    idle.send(Hello);
    idle.advance(200);
    idle.drop(idle.app.make(Poll)); // HELLO replay cannot extend the challenge
    idle.sync();
    idle.advance(ownerMs-1);
    CHECK(idle.c.owner==1);
    idle.advance(1);
    CHECK(!idle.c.owner);
}

void ownership() {
    Rig r;
    r.arm();
    r.send(Input,manual);
    Phone pending{1,456},other{2,r.app.sid},extra{1,789};
    r.exchange(pending,Hello);
    r.drop(extra.make(Hello)); // two slots per port
    r.exchange(other,Hello);
    auto p=r.exchange(other,Poll,{},Occupied);
    CHECK(!(p[0]&128) && p[9]==1);
    r.exchange(other,Release,{},Occupied);
    r.exchange(other,Input,manual,Occupied);
    r.c.disconnect(2);
    CHECK(r.c.unlocked && r.c.owner==1);
    r.drop(other.make(Stop));
    r.exchange(other,Hello);
    p=r.exchange(other,Stop);
    CHECK(!(p[0]&129) && p[9]==1 && r.c.race && !r.c.unlocked);
    auto old=r.app.make(Release);
    p=r.send(Release);
    CHECK(!(p[0]&128) && !p[9] && r.c.race);
    r.exchange(other,Poll);
    r.advance(60);
    r.exchange(other,Unlock);
    old.seq+=500;
    r.drop(old);
    CHECK(r.c.owner==2 && r.c.unlocked);
    r.c.disconnect(2);
    CHECK(!r.c.unlocked && !r.c.owner && r.c.race);
    r.send(Hello);
    CHECK(old.nonce!=r.app.ack.nonce);
    r.send(Poll);
    r.drop(old); // same sid and port, different challenge
    CHECK(r.c.owner==1 && !r.c.unlocked);
}

void modesAndProfiles() {
    Rig r;
    r.sync();
    r.send(Bench,{},WrongMode);
    r.c.outputsApproved=false;
    r.send(Begin,{},Denied);
    r.send(Trial,{1,10},Denied);
    r.c.outputsApproved=true;
    r.c.limits={{1100,1100,800},{1900,1900,2200}};
    r.send(Config,profile);
    auto fast=profile;
    fast[6]=41;
    r.send(Config,fast,BadConfig);
    auto narrow=profile;
    narrow[8]=20;
    r.send(Config,narrow,BadConfig);
    narrow[1]=4;
    r.send(Config,narrow,BadConfig);
    CHECK(r.c.cfg==profile);
    r.c.limits={};
    struct Invalid { unsigned index; uint8_t value; };
    const Invalid bad[]={{0,0},{1,16},{3,4},{5,7},{6,0},{7,101},{8,150},{9,181},
                         {10,29},{11,60},{12,0},{13,101},{14,1},{15,1}};
    for(auto item:bad) {
        auto cfg=profile;
        cfg[item.index]=item.value;
        r.send(Config,cfg,BadConfig);
        CHECK(r.c.cfg==profile && r.c.hash==0xd9e17aca);
    }
    auto lqr=profile; lqr[1]=8;
    r.c.tuning.lqr={};
    r.send(Config,lqr,BadConfig);
    r.c.tuning=syntheticTuning();
    r.send(Config,lqr);
    r.c.tuning.pd={};
    r.send(Config,profile,BadConfig);
    CHECK(r.c.cfg==lqr && r.c.servos.us==Pulses{});
}

void servos() {
    Rig r;
    auto cfg=profile;
    cfg[1]=7; // reverse all three
    cfg[2]=20; cfg[3]=5; // 1300 us
    cfg[4]=164; cfg[5]=6; // 1700 us
    cfg[6]=100; cfg[7]=50;
    cfg[8]=0; cfg[9]=180;
    r.arm(cfg);
    r.send(Input,{0,0,0,0,0,hold});
    CHECK(r.c.servos.us==Pulses{});
    auto p=r.send(Input,{0,0,0,100,uint8_t(-100),0});
    CHECK(r.c.servos.us==Pulses{2500,1100,2500} && p[8]==0);
    r.send(Input,{0,0,0,uint8_t(-100),100,90});
    CHECK(r.c.servos.us==Pulses{500,2100,1500});
    r.send(Input,{0,0,0,0,0,135});
    CHECK(r.c.servos.us==Pulses{1300,1700,1000});
    r.send(Input,{0,0,0,50,0,45});
    r.send(Stop);
    CHECK(r.c.servos.us==Pulses{1300,1700,2000} && r.c.servos.grip==45);
    r.advance(60);
    auto changed=cfg; changed[1]^=4;
    r.send(Config,changed,BadConfig);
    changed=cfg; changed[2]++;
    r.send(Config,changed,BadConfig);
    changed=cfg; changed[8]=46;
    r.send(Config,changed,BadConfig);
    changed=cfg; changed[6]=20;
    r.send(Config,changed);
    CHECK(r.c.servos.us==Pulses{1300,1700,2000});
}

void inputLimits() {
    Rig r;
    r.arm();
    r.send(Input,{76,0,0,0,0,hold}); // rounding allowance, then clamp
    r.advance(20);
    CHECK(r.c.wanted==Wheels{75,75,75,75});
    const Payload bad[]={{54,54,0,0,0,hold},{0,0,56,0,0,hold},{0,0,0,101,0,hold},
                         {0,0,0,0,uint8_t(-101),hold},{0,0,0,0,0,29},{0,0,0,0,0,151},
                         {0,0,0,0,0,hold,0,0,0,0,0,8}};
    for(auto p:bad) {
        r.send(Input,p,Range);
        CHECK(r.c.unlocked && r.c.drive==Wheels{} && r.c.outputPaused);
        r.advance(60);
        r.send(Input,manual);
    }
}

void spinMode() {
    Rig r;
    r.arm();
    r.send(Input,manual);
    CHECK(r.c.servos.us[0]>0 && r.c.servos.grip==45);
    const auto frozen=r.c.servos;
    auto spin=manual;
    spin[11]=1;
    auto p=r.send(Input,spin);
    CHECK(r.c.spinActive && (p[0]&16));
    r.advance(20);
    CHECK(r.c.wanted!=Wheels{} || r.c.drive!=Wheels{});
    spin[3]=100; spin[4]=uint8_t(-100); spin[5]=60;
    p=r.send(Input,spin);
    CHECK((p[0]&16) && r.c.servos.us==frozen.us && r.c.servos.grip==frozen.grip);
    auto normal=manual;
    normal[3]=0; normal[4]=0; normal[5]=hold;
    p=r.send(Input,normal);
    CHECK(!r.c.spinActive && !(p[0]&16));
}

void autoRoute() {
    using Phase=AutoRoute::Phase;
    // Same bytes as PilotTest.routePackets, including warning and speed cap.
    Payload run{30,35,0,0,0,hold,0,0,211,222,3,6,80,100,115,0};
    Rig r;
    r.arm();
    r.c.tuning.singlePhaseLB=true;
    r.c.tuning.encoderSign={-1,1,1,1};
    auto ack=r.send(Input,run);
    CHECK(ack[10]==211 && (ack[12]>>5)==1 && r.c.autoWarn);
    run[11]=4;
    bool right=false, slowed=false;
    for(int i=0;i<1500 && r.c.route.active();i++) {
        const auto& q=r.c.route;
        const bool moving=r.c.drive!=Wheels{};
        const int ticks=moving ? q.command/2 : 0;
        if(q.phase==Phase::Right && moving) {
            right=true;
            CHECK(q.command<=35);
            if(q.command<35) slowed=true;
        }
        r.now+=20;
        r.c.imu.sample(r.now,0,!moving,-1);
        r.c.measure({-ticks,q.lateral()?-ticks:ticks,ticks/4,ticks},20,r.now);
        if(i%5==0) ack=r.send(Input,run);
        if(r.c.route.phase==Phase::Coast) {
            CHECK(r.c.drive==Wheels{});
            CHECK(r.c.route.progress()>=975 && r.c.route.progress()<995);
        }
        if(q.phase==Phase::Right && r.c.wanted[0]>0)
            CHECK(r.c.wanted[1]<0 && r.c.wanted[2]<0 && r.c.wanted[3]>0);
    }
    CHECK(r.c.faults==0 && r.c.unlocked);
    CHECK(right);
    CHECK(slowed);
    CHECK(!r.c.autoWarn && !r.c.spinActive);
    CHECK(r.c.route.phase==Phase::Done && r.c.drive==Wheels{});
    ack=r.send(Input,run);
    CHECK((ack[12]>>5)==5 && (word(ack,11)&8191)>=694 && (word(ack,11)&8191)<705);
    r.keep(300,Input,run);
    CHECK(r.c.route.phase==Phase::Done && r.c.drive==Wheels{});
    r.send(Input,{0,0,0,0,0,hold});
    CHECK(!r.c.route.plan.id);
    r.send(Input,run);
    r.advance(80);
    r.send(Stop);
    CHECK(!r.c.route.active() && !r.c.unlocked && r.c.drive==Wheels{});
    r.send(Input,run,Denied);

    Rig lost;
    lost.arm();
    lost.send(Input,run);
    lost.advance(100);
    const auto saved=lost.c.route.distance;
    lost.c.measure({10000,0,0,0},20,lost.now);
    CHECK(lost.c.outputPaused && lost.c.route.active() && lost.c.drive==Wheels{});
    lost.advance(40);
    CHECK(lost.c.drive==Wheels{} && lost.c.route.distance==saved);
    lost.send(Input,run);
    lost.advance(60);
    CHECK(lost.c.route.distance>saved && lost.c.drive!=Wheels{});
    lost.advance(leaseMs);
    CHECK(!lost.c.route.active() && !lost.c.unlocked && lost.c.drive==Wheels{});

    Rig invalid;
    invalid.arm();
    run[11]=5;
    invalid.send(Input,run,Range);
    CHECK(!invalid.c.spinActive && !invalid.c.route.active());

    AutoRoute stalled;
    stalled.start({1,30,30,990,80,100,100},0);
    for(unsigned t=20;t<=1500;t+=20) stalled.advance({},r.c.tuning,0,20,t,true);
    CHECK(stalled.phase==Phase::Aborted && stalled.command==0);
}

void repeatedInvalidInput() {
    Rig r;
    r.arm();
    for(int i=0;i<3;++i) r.send(Input,{101,0,0,0,0,hold},Range);
    CHECK(r.c.owner && !r.c.unlocked && r.c.race && r.c.outputPaused);
}
void actions() {
    Rig r;
    r.arm();
    auto p=r.send(Input,action);
    CHECK(word(p,10)==1 && !p[12] && !(p[0]&8));
    CHECK(r.c.servos.us==Pulses{1400,0,1000});
    r.advance(100);
    auto repeat=action; repeat[0]=20;
    r.send(Input,repeat);
    r.advance(49);
    CHECK(!r.c.step.done && r.c.wanted[0]==20);
    r.advance(1);
    p=r.send(Input,repeat);
    CHECK((p[0]&8) && p[8]==45 && r.c.servos.us==Pulses{1500,0,1000});
    r.send(Input,{0,0,0,0,0,hold,1,0,1,100});
    CHECK(!r.c.step.done && r.c.step.input[8]==1);
    r.advance(100);
    p=r.send(Poll);
    CHECK((p[0]&8) && p[12]==1 && word(p,10)==1);
    r.send(Input,{0,0,0,25,0,hold,1,0,2,100});
    p=r.send(Input,{15,0,0,0,25,hold});
    CHECK(!word(p,10) && !p[12] && !(p[0]&8) && r.c.servos.us==Pulses{1500,1400,1000});
    r.advance(20);
    CHECK(r.c.wanted[0]==15);
    r.send(Input,action,BadStep);
    CHECK(r.c.unlocked && r.c.highWater==1 && r.c.outputPaused);
    r.advance(60);
    auto next=action; next[6]=2;
    r.send(Input,next);
    r.send(Stop);
    r.advance(60);
    r.send(Unlock);
    r.send(Input,next,BadStep);
    r.send(Release);
    CHECK(!r.c.highWater);
    for(unsigned index:{3,5,8,9}) {
        Rig invalid;
        invalid.arm();
        invalid.send(Input,action);
        auto changed=action; ++changed[index];
        invalid.send(Input,changed,BadStep);
        CHECK(invalid.c.unlocked && invalid.c.outputPaused && !invalid.c.step.id());
    }
    const Payload bad[]={{0,0,0,0,0,hold,0,0,1},{0,0,0,0,0,hold,0,0,0,100},
                         {0,0,0,0,0,hold,1,0,0,99},{0,0,0,0,0,hold,1,0,0,185,11},
                         {0,0,0,0,0,hold,1,0,1,100},{0,0,0,0,0,hold,1,0,24,100}};
    for(auto input:bad) {
        Rig invalid;
        invalid.arm();
        invalid.send(Input,input,BadStep);
        CHECK(invalid.c.unlocked && invalid.c.outputPaused && invalid.c.servos.us==Pulses{});
    }
}

void restartInterruptedStep() {
    Rig r;
    r.arm();
    r.send(Input,action);
    r.advance(40);
    r.c.pauseMotion(r.now);
    CHECK(r.c.owner && !r.c.unlocked && r.c.servos.grip==45);
    r.advance(stationaryMs);
    r.send(Unlock);
    CHECK(word(r.send(Input,action),10)==1);
    r.send(Stop);
    r.advance(stationaryMs);
    r.send(Unlock);
    r.send(Input,action,BadStep);
}
void leases() {
    Rig r(UINT32_MAX-109);
    r.arm();
    r.advance(219);
    r.send(Input,manual);
    r.advance(1);
    r.send(Poll);
    r.keep(600);
    r.advance(leaseMs-602);
    CHECK(r.c.unlocked && r.c.drive[0]>0);
    r.advance(1);
    CHECK(r.c.owner==1 && !r.c.unlocked && r.c.race && !r.c.faults);
    CHECK(r.c.drive==Wheels{} && r.c.servos.grip==45);
    r.send(Poll);
    r.send(Input,manual,Denied);
    r.keep(100);
    r.send(Unlock);
    r.send(Input,manual);

    Rig idle;
    idle.arm();
    idle.keep(200);
    idle.advance(leaseMs-200);
    CHECK(idle.c.owner==1 && !idle.c.unlocked && idle.c.race);
    idle.advance(ownerMs-(leaseMs-200));
    CHECK(!idle.c.owner);
}

void permissions() {
    Rig r(UINT32_MAX-999);
    r.sync();
    r.send(Begin);
    r.keep(900);
    CHECK(word(r.send(Poll),2)==600);
    r.advance(100);
    CHECK(word(r.send(Poll),2)==599 && r.now==0);
    r.send(Begin,{},Denied);
    r.send(Trial,{1,25},Denied);
    r.keep(598900);
    CHECK(word(r.send(Unlock),2)==1);
    r.send(Input,manual);
    r.advance(99);
    CHECK(r.c.race && r.c.drive[0]>0);
    r.advance(1);
    CHECK(!word(r.send(Poll),2) && !r.c.race && !r.c.unlocked && r.c.drive==Wheels{});

}

void trialAndJog() {
    Rig t;
    t.sync();
    for(const Payload p:{Payload{0,1},Payload{1,31},Payload{2,uint8_t(-31)},
                         Payload{3,29},Payload{3,151},Payload{3,90,1}}) t.send(Trial,p,Range);
    CHECK(t.send(Trial,{1,0})[0]&64);
    CHECK(t.c.servos.us==Pulses{1500,0,0});
    t.send(Trial,{2,30},Denied);
    CHECK(!t.c.servos.us[1]);
    t.send(Stop);
    t.advance(60);
    t.send(Trial,{2,uint8_t(-30)});
    t.send(Config,profile,Denied);
    t.send(Begin,{},Denied);
    t.keep(900,Trial,{2,uint8_t(-30)});
    t.advance(99);
    CHECK(t.c.busy() && t.c.servos.us==Pulses{1500,1620,0});
    t.advance(1);
    CHECK(t.c.owner && !t.c.busy() && t.c.servos.us==Pulses{1500,1500,0});
    t.advance(60);
    t.send(Trial,{2,uint8_t(-30)},Denied);
    t.send(Poll);
    CHECK(t.send(Trial,{3,135})[8]==135);
    t.send(Stop);
    CHECK(t.c.servos.us[2]==2000);

    Rig b;
    b.sync();
    b.send(Jog,{4,0},Range);
    b.send(Jog,{4,5},Range);
    b.send(Jog,{3,1},Range);
    b.send(Jog,{4,3});
    b.keep(2900,Jog,{4,3});
    b.advance(99);
    CHECK(b.c.drive==Wheels{0,0,15,0});
    b.advance(1);
    CHECK(b.c.owner && !b.c.busy() && b.c.drive==Wheels{});
    b.advance(60);
    b.send(Jog,{4,3},Denied);
}

void faults() {
    Rig r;
    r.arm();
    r.send(Input,manual);
    r.advance(40);
    r.c.trip(Power,r.now);
    CHECK(!r.c.unlocked && !r.c.race && r.c.drive==Wheels{} && r.c.servos.us==Pulses{});
    CHECK(r.c.snapshot.cause==Power && r.c.snapshot.duty[0]>0);
    r.keep(400);
    r.advance(99);
    CHECK(r.send(Clear,{},Denied)[1]==1);
    r.advance(100);
    CHECK(r.send(Poll)[0]&4);
    r.send(Clear);
    CHECK(!r.c.faults && !r.c.race && !r.c.unlocked);
    r.send(Unlock,{},Denied);
    r.c.trip(Encoder,r.now);
    r.c.trip(Pins,r.now);
    r.keep(500);
    CHECK(r.c.first==Encoder && r.send(Clear,{},Denied)[1]==2);
    CHECK(r.c.faults==(Encoder|Pins));

    for(const auto fault:{Deadline,Encoder,Reversal}) {
        Rig recovered;
        recovered.arm();
        recovered.send(Input,manual);
        recovered.advance(40);
        recovered.c.trip(fault,recovered.now);
        recovered.send(Clear,{},Denied);
        recovered.keep(600);
        recovered.send(Clear);
        CHECK(recovered.c.owner && !recovered.c.unlocked && recovered.c.outputPaused);
        CHECK(recovered.c.drive==Wheels{} && recovered.c.servos.us==Pulses{});
    }
    Rig stale;
    stale.arm();
    stale.now+=ImuSensor::timeoutMs;
    CHECK(stale.send(Poll)[1]==0);
    CHECK(!stale.c.unlocked && stale.c.race && stale.c.owner && !stale.c.faults);
    stale.now+=ImuSensor::confirmedMs-ImuSensor::timeoutMs;
    CHECK(stale.send(Poll)[1]==4);
    stale.send(Begin,{},Faulted);
}
} // namespace

int main() {
    handshake();
    freshness();
    ownership();
    modesAndProfiles();
    servos();
    inputLimits();
    spinMode();
    autoRoute();
    repeatedInvalidInput();
    actions();
    restartInterruptedStep();
    leases();
    permissions();
    trialAndJog();
    faults();
}

#include "link_internal.hpp"
#include "indicators.hpp"
#include <vehicle_key.hpp>
#ifdef DRIVERBOARD_ENCODER_AB
#include "encoder_diag.hpp"
#elif defined(DRIVERBOARD_MONITOR_LB)
#include "lb_monitor.hpp"
#endif
#include <cstdio>

namespace DriverBoard {
void receive(Controller& c) {
    using namespace link_impl;
    if(!c.keyed) return;
    static bool btWasUp=false;
    const bool bt=bluetooth();
    if(!bt && (btWasUp || ports[1].head!=ports[1].tail)) {
        Guard lock;
        linkInterrupted(2);
        discardInput(2);
    }
    btWasUp=bt;
    unsigned count=collect(0,0);
    if(bt) count=collect(1,count);
    if(!count) return;
    {
        Guard lock;
        reconcile(c);
        c.tick(ms);
    }
    // Only commands fresh at batch entry can preempt. A later-sequence INPUT may
    // have arrived ahead of STOP over UDP. Do not consume its sequence number first.
    bool stopping=false,manual=false;
    for(unsigned i=0;i<count;++i) {
        const auto candidate=batch[i];
        const auto& q=candidate.packet;
        if(batch[i].epoch!=ports[q.source-1].epoch) continue;
        const bool halt=c.priority(q,ms,false);
        const bool takeover=c.priority(q,ms,true);
        if(!halt && !takeover) continue;
        stopping|=halt;
        manual|=takeover;
        for(unsigned j=0;j<i;++j) {
            const auto& earlier=batch[j].packet;
            if(earlier.source!=q.source || earlier.sid!=q.sid || earlier.seq<=q.seq) continue;
            for(unsigned k=i;k>j;--k) batch[k]=batch[k-1];
            batch[j]=candidate;
            break;
        }
    }
    // Withdraw old outputs immediately, before encoding even the first preceding ACK.
    if(stopping) {
        Guard lock;
        reconcile(c);
        for(unsigned i=0;i<count;++i) {
            const auto& q=batch[i].packet;
            if(batch[i].epoch==ports[q.source-1].epoch && c.priority(q,ms,false)) {
                c.stop();
                commit(c);
                break;
            }
        }
    }
    for(unsigned i=0;i<count;++i) {
        const auto& q=batch[i].packet;
        const unsigned index=q.source-1;
        const bool motion=q.op==Input || q.op==Trial || q.op==Jog || q.op==Unlock ||
                          q.op==Begin || q.op==Bench;
        const bool veto=(motion && stopping) || (manual && q.op==Input && word(q.p,6));
        Packet ack;
        {
            Guard lock;
            reconcile(c);
            if(batch[i].epoch!=ports[index].epoch || (index==1 && !bluetooth())) continue;
            if(!c.handle(q,ms,q.op==Hello ? challenge() : 0,ack,veto)) continue;
            if(ack.p[13]==Ok) ports[index].rxErrors=0;
            commit(c);
            if(reconcile(c) && c.faults) ack.p[13]=Faulted;
            c.status(ack,ms);
            ack.p[8]=appliedGrip();
        }
        const auto wire=encode(ack,vehicleKey); // HMAC never holds PRIMASK
        if(!wire[0]) linkLost(q.source);
        else send(index,wire.data(),wire.size()); // a full reply queue is not a disconnect
    }
}
void reportYaw(const Controller& c,uint32_t now) {
    char line[56];
    const int n=std::snprintf(line,sizeof line,"Y,%lu,%d,%d\n",(unsigned long)now,
                             int(c.yawCommand*100),int(c.imu.rate()*100));
    if(n>0 && unsigned(n)<sizeof line)
        link_impl::send(2,reinterpret_cast<const uint8_t*>(line),n);
}
void report(const Controller& c) {
    using namespace link_impl;
    static uint32_t at;
    const auto now=ms;
#ifdef DRIVERBOARD_PULSE
    static uint32_t lastPulse;
#ifdef DRIVERBOARD_LOOP
    const auto p=loopInfo();
    if(now-lastPulse>=20) {
        lastPulse=now;
        char status[96];
        const int size=std::snprintf(status,sizeof status,"LOOP,%lu,%s,%s,%d,%d,%u,%lu\n",
            (unsigned long)now,p.name,p.phase,c.rpm[p.index],p.duty,unsigned(stby()),(unsigned long)c.counter[p.index]);
        if(size>0 && unsigned(size)<sizeof status) send(2,reinterpret_cast<const uint8_t*>(status),size);
    }
#else
    // Capture each change even when SW2 is not aligned to the periodic report.
    static unsigned priorDuty;
    const auto p=pulseInfo();
#ifdef DRIVERBOARD_DEADZONE
    static uint32_t lastTarget;
    if(now-lastTarget>=250) {
        lastTarget=now;
        char status[56];
        const int size=std::snprintf(status,sizeof status,"FIXED,%lu,%s,%u,%lu\n",
            (unsigned long)now,p.name,p.target,(unsigned long)pulseDurationMs);
        if(size>0 && unsigned(size)<sizeof status) send(2,reinterpret_cast<const uint8_t*>(status),size);
    }
#endif
    if(now-lastPulse>=20 || p.duty!=priorDuty) {
        priorDuty=p.duty;
        lastPulse=now;
        char status[80];
#ifdef DRIVERBOARD_REVERSE
        const int duty=-int(p.duty);
#else
        const int duty=int(p.duty);
#endif
        const int size=std::snprintf(status,sizeof status,"PULSE,%lu,%s,%s,%d,%u,%lu\n",
            (unsigned long)now,p.name,p.phase,duty,unsigned(stby()),(unsigned long)c.counter[p.index]);
        if(size>0 && unsigned(size)<sizeof status) send(2,reinterpret_cast<const uint8_t*>(status),size);
    }
#endif
#endif
    if(now-at<100) return;
    at=now;
#ifdef DRIVERBOARD_PULSE
    Wheels reported{};
#ifdef DRIVERBOARD_LOOP
    const auto info=loopInfo();
#else
    const auto info=pulseInfo();
#endif
    reported[info.index]=int(info.duty);
#else
    const auto& reported=c.drive;
#endif
    char line[220];
    const int n=std::snprintf(line,sizeof line,
        "V2,%s,%lu,%u,%lu,%lu,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%d,%d,%d,%d,%d,%lu,%lu,%lu,%lu,%lu,%lu,%lu\n",
        c.mode==Mode::Race?"RACE":c.mode==Mode::Bench?"BENCH":"MONITOR",
        (unsigned long)now,unsigned(c.owner),(unsigned long)c.faults,(unsigned long)c.first,
        unsigned(stby()),unsigned(c.keyed),unsigned(c.outputsApproved),unsigned(c.imu.ready(now)),
        unsigned(c.configured),unsigned(c.unlocked),c.raceSeconds(now),unsigned(c.bench),
        reported[0],reported[1],reported[2],reported[3],c.rpm[0],c.rpm[1],c.rpm[2],c.rpm[3],
        (unsigned long)c.counter[0],(unsigned long)c.counter[1],
        (unsigned long)c.counter[2],(unsigned long)c.counter[3],(unsigned long)resetReason,
        (unsigned long)c.stamp,(unsigned long)c.snapshot.at);
    if(n>0 && unsigned(n)<sizeof line) send(2,reinterpret_cast<const uint8_t*>(line),n);
#ifdef DRIVERBOARD_ENCODER_AB
    // Stagger wheel reports to keep even the longest V2 + CAL burst within TX capacity.
    static unsigned wheel;
    const int len=ab::serialLine(line,sizeof line,now,wheel,ab::snapshot());
    if(len>0 && unsigned(len)<sizeof line && send(2,reinterpret_cast<const uint8_t*>(line),len))
        wheel=(wheel+1)%4;
#elif defined(DRIVERBOARD_MONITOR_LB)
    const int len=lb::line(line,sizeof line,now,c);
    if(len>0 && unsigned(len)<sizeof line) send(2,reinterpret_cast<const uint8_t*>(line),len);
#endif
#ifdef DRIVERBOARD_PREVIEW
    const auto& v=lb::preview;
    const int k=std::snprintf(line,sizeof line,"SIM,%lu,%s,%s,%u,%u\n",
        (unsigned long)now,v.name(),v.label(),v.percent,unsigned(stby()));
    if(k>0 && unsigned(k)<sizeof line) send(2,reinterpret_cast<const uint8_t*>(line),k);
#endif
    static uint32_t diagAt;
    if(now-diagAt>=500) {
        diagAt=now;
        const int cal=std::snprintf(line,sizeof line,"CAL,DriverBoard,%lu,%u,%u,%lu\n",
            (unsigned long)now,unsigned(c.imu.fresh(now)),c.imu.progress(),
            (unsigned long)(now-c.imu.stamp()));
        if(cal>0 && unsigned(cal)<sizeof line) send(2,reinterpret_cast<const uint8_t*>(line),cal);
        const auto& b=busStartup;
        const int count=std::snprintf(line,sizeof line,"BUS,DriverBoard,%u,%u,%u,%u,%u\n",
            unsigned(b.scl),unsigned(b.sda),unsigned(b.busy),b.clocks,unsigned(b.ready));
        if(count>0 && unsigned(count)<sizeof line) send(2,reinterpret_cast<const uint8_t*>(line),count);
    }
}
} // namespace DriverBoard

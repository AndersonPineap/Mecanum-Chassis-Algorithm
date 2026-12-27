#include "link_internal.hpp"
#include "indicators.hpp"
#include "lb_monitor.hpp"
#include <vehicle_key.hpp>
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
    if(now-at<100) return;
    at=now;
    const auto& reported=c.drive;
    char line[220];
    const int n=std::snprintf(line,sizeof line,
        "V2,%s,%lu,%u,%lu,%lu,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%d,%d,%d,%d,%d,%lu,%lu,%lu,%lu,%lu,%lu,%lu\n",
        "RACE",
        (unsigned long)now,unsigned(c.owner),(unsigned long)c.faults,(unsigned long)c.first,
        unsigned(stby()),unsigned(c.keyed),unsigned(c.outputsApproved),unsigned(c.imu.ready(now)),
        unsigned(c.configured),unsigned(c.unlocked),c.raceSeconds(now),0u,
        reported[0],reported[1],reported[2],reported[3],c.rpm[0],c.rpm[1],c.rpm[2],c.rpm[3],
        (unsigned long)c.counter[0],(unsigned long)c.counter[1],
        (unsigned long)c.counter[2],(unsigned long)c.counter[3],(unsigned long)resetReason,
        (unsigned long)c.stamp,(unsigned long)c.snapshot.at);
    if(n>0 && unsigned(n)<sizeof line) send(2,reinterpret_cast<const uint8_t*>(line),n);
    const int len=lb::line(line,sizeof line,now,c);
    if(len>0 && unsigned(len)<sizeof line) send(2,reinterpret_cast<const uint8_t*>(line),len);
    if(c.route.plan.id) {
        const int size=std::snprintf(line,sizeof line,"ROUTE,%lu,%u,%u,%u,%d\n",
            (unsigned long)now,unsigned(c.route.plan.id),unsigned(c.route.phase),
            unsigned(c.route.progress()),int(c.route.heading*100));
        if(size>0 && unsigned(size)<sizeof line) send(2,reinterpret_cast<const uint8_t*>(line),size);
    }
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

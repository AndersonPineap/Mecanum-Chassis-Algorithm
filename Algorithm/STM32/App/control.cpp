#include "control.hpp"
#include <algorithm>
#include <cstdlib>

namespace DriverBoard {
namespace {
bool zero(const Payload& p,unsigned start=0) {
    for(unsigned i=start;i<p.size();++i) if(p[i]) return false;
    return true;
}
void put(Payload& p,unsigned i,uint32_t x,unsigned n) {
    for(unsigned j=0;j<n;++j) p[i+j]=uint8_t(x>>(8*j));
}
uint8_t mainFault(uint32_t bits) {
    if(bits&Power) return 1;
    if(bits&Pins) return 2;
    if(bits&Servo) return 7;
    if(bits&(Clock|Deadline)) return 6;
    if(bits&(Encoder|Reversal)) return 3;
    if(bits&Imu) return 4;
    return bits ? 8 : 0;
}
}
unsigned Controller::raceSeconds(uint32_t now) const {
    return race && now-raceAt<raceMs ? (raceMs-(now-raceAt)+999)/1000 : 0;
}
bool Controller::clearable(uint32_t now) const {
    constexpr uint32_t recoverable=Power|Imu|Deadline|Encoder|Reversal;
    return faults && !(faults & ~recoverable) && lockedStill() && imu.ready(now)
           && sampleOk && !badSamples && now-lastSampleOk<sampleDeadlineMs && now-lastUnsafe>=500;
}
void Controller::stop() {
    if(leased()) still=0;
    Motion::stop();
    unlocked=false;
    step={};
    restartStep=0;
    channel=value=0;
    holdingGrip=true;
    servos.neutral(cfg);
}
void Controller::pauseMotion(uint32_t now,bool keepUnlocked) {
    const bool retain=keepUnlocked && unlocked;
    const auto interruptedStep=step.id()?step.id():restartStep;
    testBlocked=testBlocked || busy();
    stop();
    restartStep=interruptedStep;
    unlocked=retain;
    outputPaused=true;
    lastUnsafe=now;
}
void Controller::disconnect(uint8_t port) {
    if(port!=1 && port!=2) return;
    for(auto& s:sessions[port-1]) s={};
    if(owner!=port) return;
    stop();
    servos={};
    outputPaused=true;
    invalidInputs=0;
    testBlocked=false;
    owner=0;
    ownerSid=0;
    bench=false;
    highWater=0;
}
void Controller::trip(uint32_t why,uint32_t now) {
    if(!faults) {
        first=why;
        snapshot={why,now,owner,wanted,drive,rpm};
    }
    faults|=why;
    lastUnsafe=now;
    race=bench=false;
    stop();
    servos={};
    outputPaused=true;
}
void Controller::tick(uint32_t now) {
    imu.service(now);
    if(imu.failed(now)) trip(Imu,now);
    else if(leased() && !imu.ready(now)) pauseMotion(now);
    if(owner && now-lastOwner>=ownerMs) disconnect(owner);
    if((leased() && now-lastMotionAt>=leaseMs) ||
       (busy() && now-trialAt>=(channel==4?jogMs:trialMs))) pauseMotion(now);
    if(race && now-raceAt>=raceMs) { race=false; pauseMotion(now); }
    if(bench && now-benchAt>=benchMs) { bench=false; pauseMotion(now); }
    if(step.id() && !step.done && now-step.at>=step.duration()) {
        step.done=true;
        servos.neutral(cfg);
    }
    for(unsigned i=0;i<2;++i) for(auto& s:sessions[i]) {
        if(s.sid && !(i+1==owner && s.sid==ownerSid) && now-s.created>=challengeMs) s={};
    }
}
void Controller::measure(const Wheels& inc,uint32_t dt,uint32_t now) {
    const auto prior=drive;
    const auto request=wanted;
    if(auto why=sample(inc,dt,now,imu.rate(),tuning)) {
        if(rejectedSample && ++badSamples<3) {
            pauseMotion(now,true);
            return;
        }
        const bool initial=!faults;
        trip(why,now);
        if(initial) { snapshot.duty=prior; snapshot.request=request; }
        return;
    }
    badSamples=0;
    lastSampleOk=now;
    sampleOk=true;
    if(!lockedStill() || !imu.ready(now)) lastUnsafe=now;
}

Result Controller::input(const Payload& p,uint32_t now) {
    const int f=signedByte(p[0]), r=signedByte(p[1]), y=signedByte(p[2]);
    const int a=signedByte(p[3]), b=signedByte(p[4]);
    const int limit=cfg[12]+1;
    if(!zero(p,11) || std::abs(f)>100 || std::abs(r)>100 || f*f+r*r>limit*limit ||
       std::abs(y)>cfg[13] || std::abs(a)>100 || std::abs(b)>100 ||
       (p[5]!=hold && (p[5]<cfg[8] || p[5]>cfg[9]))) return Range;
    const auto id=word(p,6), duration=word(p,9);
    const unsigned index=p[8];
    if(!id) {
        if(index || duration) return BadStep;
        step={};
        restartStep=0;
    } else {
        if(index>=24 || duration<100 || duration>3000) return BadStep;
        if(step.id()==id && step.input[8]==index) {
            if(!std::equal(p.begin()+3,p.end(),step.input.begin()+3)) return BadStep;
            // A repeat only replaces the chassis input. Never restart the timer or the axes.
            command(f,r,y,cfg[12],cfg[13],cfg[1]&8);
            return Ok;
        }
        const bool start=!step.id() && index==0 && (id>highWater || id==restartStep);
        const bool next=step.done && step.id()==id && index==unsigned(step.input[8])+1;
        if(!start && !next) return BadStep;
        step={p,now,false};
        highWater=id;
        restartStep=0;
    }
    command(f,r,y,cfg[12],cfg[13],cfg[1]&8);
    servos.axis(cfg,0,a);
    servos.axis(cfg,1,b);
    holdingGrip=p[5]==hold;
    servos.claw(cfg,p[5]);
    return Ok;
}
Result Controller::test(const Payload& p,bool wheel,uint32_t now) {
    if(testBlocked || race || unlocked || (wheel && !bench)) return Denied;
    const uint8_t ch=p[0], v=p[1];
    if(!zero(p,2)) return Range;
    if(wheel) {
        if(ch!=4 || v<1 || v>4) return Range;
    } else if(ch<1 || ch>3 || (ch==3 ? v<cfg[8] || v>cfg[9] : std::abs(signedByte(v))>30))
        return Range;
    if(busy()) return channel==ch && value==v ? Ok : Denied;
    if(!lockedStill()) return Denied;
    trialAt=now;
    channel=ch;
    value=v;
    holdingGrip=ch!=3;
    if(wheel) jog(v);
    else if(ch==3) servos.claw(cfg,v);
    else servos.axis(cfg,ch-1,signedByte(v),true);
    return Ok;
}
Result Controller::apply(const Packet& q,uint32_t now) {
    const auto& p=q.p;
    if(q.op!=Config && q.op!=Input && q.op!=Trial && q.op!=Jog && !zero(p)) return Range;
    if(q.op==Stop) { stop(); testBlocked=false; return Ok; }
    if(q.op==Poll && !owner) { owner=q.source; ownerSid=q.sid; }
    if(!mine(q)) return Occupied;
    if(q.op==Poll) {
        // A stationary POLL acknowledges that the caller has left the held trial.
        if(testBlocked && lockedStill() && !faults && imu.ready(now) && !badSamples) testBlocked=false;
        return Ok;
    }
    if(q.op==Release) { disconnect(owner); return Ok; }
    if(q.op==Clear) {
        if(!clearable(now)) return Denied;
        faults=0;
        pauseMotion(now);
        return Ok;
    }
    if(faults) return Faulted;
    if(q.op==End) {
        if(mode!=Mode::Race) return WrongMode;
        stop(); race=false;
        return Ok;
    }
    if(q.op==Config) {
        if(!lockedStill()) return Denied;
        // A monitor or test stand may inspect a PD profile without running a wheel loop.
        if(!limits.accepts(p) || !servos.compatible(p) ||
           ((mode==Mode::Race || (p[1]&8)) && !tuning.valid(p[1]&8))) return BadConfig;
        Motion::stop();
        cfg=p;
        hash=configCrc(cfg);
        configured=true;
        return Ok;
    }
    if(mode==Mode::Monitor || ((q.op==Begin || q.op==Unlock || q.op==Input) && mode!=Mode::Race)
       || ((q.op==Bench || q.op==Jog) && mode!=Mode::Bench)) return WrongMode;
    if(!configured) return BadConfig;
    if(!outputsApproved || !imu.ready(now) || badSamples) return Denied;
    switch(q.op) {
    case Begin:
        if(!lockedStill() || race) return Denied;
        race=true; raceAt=now;
        return Ok;
    case Unlock:
        if(!lockedStill() || !race) return Denied;
        Motion::stop();
        unlocked=true;
        return Ok;
    case Input:
        if(!unlocked || !race) return Denied;
        return input(p,now);
    case Bench:
        if(!lockedStill() || bench) return Denied;
        bench=true; benchAt=now;
        return Ok;
    case Trial: case Jog:
        return test(p,q.op==Jog,now);
    default: return Denied;
    }
}
bool Controller::priority(const Packet& q,uint32_t now,bool manual) const {
    if(q.source<1 || q.source>2) return false;
    if(manual) {
        if(q.op!=Input || word(q.p,6) || !mine(q) || !unlocked) return false;
    } else if(!zero(q.p) || !(q.op==Stop || (mine(q) && (q.op==Release ||
                 (mode==Mode::Race && q.op==End))))) return false;
    for(const auto& s:sessions[q.source-1]) if(s.fresh(q,now)) return true;
    return false;
}
bool Controller::handle(const Packet& q,uint32_t now,uint32_t random,Packet& ack,bool suppress) {
    tick(now);
    if(!keyed || q.source<1 || q.source>2 || !q.sid || !q.seq || q.op>Release) return false;
    Session* current=nullptr;
    Session* empty=nullptr;
    for(auto& s:sessions[q.source-1]) {
        if(s.sid==q.sid) current=&s;
        if(!s.sid) empty=&s;
    }
    if(q.op==Hello) {
        if(q.tick || q.nonce || !zero(q.p)) return false;
        if(!current) {
            if(!empty || !random) return false;
            current=empty;
            current->sid=q.sid;
            current->nonce=random;
            current->created=now;
        }
        if(q.seq<=current->seq) return false;
    } else if(!current || !current->fresh(q,now)) return false;
    current->seq=q.seq;
    ack={};
    ack.op=128; ack.sid=q.sid; ack.seq=q.seq; ack.nonce=current->nonce;
    ack.source=q.source; ack.tick=now;
    const Result result=q.op==Hello ? Ok : suppress ? Denied : apply(q,now);
    if(current->sid) {
        current->remember(now);
        if(q.op==Poll && zero(q.p)) current->created=now;
    }
    if(mine(q) && q.op!=Hello) {
        if(result==Ok) {
            lastOwner=now;
            if(q.op==Unlock || q.op==Input || q.op==Trial || q.op==Jog) {
                stamp=q.tick; // Echoed tick is retained for diagnostics and freshness only.
                lastMotionAt=now;
                invalidInputs=0;
                outputPaused=false;
            }
        } else if(!suppress && (q.op==Input || q.op==Trial || q.op==Jog)) {
            const bool transient=q.op==Input && (result==Range || result==BadStep);
            pauseMotion(now,(transient && ++invalidInputs<3) || (q.op==Input && badSamples));
        }
    }
    ack.p[13]=result;
    status(ack,now);
    return true;
}
void Controller::status(Packet& ack,uint32_t now) const {
    auto& p=ack.p;
    p[0]=unlocked | (stopped()<<1) | (clearable(now)<<2) | (step.done<<3) |
         (bench<<4) | (configured<<5) | (busy()<<6) | (mine(ack)<<7);
    p[1]=mainFault(faults);
    put(p,2,raceSeconds(now),2);
    put(p,4,hash,4);
    p[8]=servos.grip;
    p[9]=owner;
    put(p,10,step.id(),2);
    p[12]=step.input[8];
    p[14]=static_cast<uint8_t>(mode);
    p[15]=configured?cfg[0]:0;
}
} // namespace DriverBoard

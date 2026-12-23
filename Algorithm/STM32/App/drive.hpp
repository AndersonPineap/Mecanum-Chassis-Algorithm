#pragma once
#include "control.hpp"

namespace DriverBoard {
struct Frame {
    uint32_t direction=0;
    uint32_t compare[4]{};
    bool prepare(const Wheels& wheels,const Wheels& signs,int limit) {
        *this={};
        if(wheels==Wheels{}) return true; // entire bridge in standby
        if(limit<1 || limit>100) return false;
        for(unsigned i=0;i<4;++i) {
            const int x=wheels[i];
            if(x < -limit || x>limit || (signs[i]!=1 && signs[i]!=-1)) return false;
            // With common STBY high, 11 is the explicit TB6612 short brake state.
            const unsigned pair=!x ? 3u : x*signs[i]>0 ? 1u : 2u;
            direction|=pair<<(2*i);
            compare[i]=unsigned(x<0 ? -x : x)*84;
        }
        return true;
    }
    bool on() const { return direction!=0; }
    bool allows(const Frame& next) const {
        for(unsigned i=0;i<4;++i) {
            if(compare[i] && next.compare[i] && (((direction^next.direction)>>(2*i))&3))
                return false;
        }
        return true;
    }
};
// Copied atomically at commit. TIM7 never reads a half-updated Controller.
struct Watch {
    uint8_t owner=0;
    bool leased=false, race=false, bench=false, paused=false;
    uint32_t motionAt=0, ownerAt=0, raceAt=0, benchAt=0, imuAt=0;
    uint32_t testAt=0, testLimit=0, stepAt=0, stepLimit=0;
    Servos neutral{};
    void capture(const Controller& c) {
        owner=c.owner;
        leased=c.leased(); race=c.race; bench=c.bench; paused=c.outputPaused;
        motionAt=c.lastMotionAt; ownerAt=c.lastOwner; raceAt=c.raceAt; benchAt=c.benchAt;
        imuAt=c.imu.stamp();
        testAt=c.trialAt; testLimit=!c.busy()?0:c.channel==4?jogMs:trialMs;
        stepAt=c.step.at; stepLimit=c.step.done ? 0 : c.step.duration();
        neutral=c.servos;
        neutral.neutral(c.cfg);
    }
    bool lost(uint32_t now) const {
        return owner && now-ownerAt>=ownerMs;
    }
    bool motionExpired(uint32_t now) const {
        return (leased && now-motionAt>=leaseMs) || (testLimit && now-testAt>=testLimit);
    }
    bool expired(uint32_t now) const {
        return (race && now-raceAt>=raceMs) || (bench && now-benchAt>=benchMs);
    }
};
} // namespace DriverBoard

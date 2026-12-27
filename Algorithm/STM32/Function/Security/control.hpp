#pragma once
#include "motion.hpp"
#include "route.hpp"
#include "servo.hpp"
#include "imu.hpp"
#include "wire.hpp"

namespace DriverBoard {
constexpr uint32_t leaseMs=700, commandAgeMs=220, ownerMs=1500, challengeMs=400, foregroundMs=70;
constexpr uint32_t raceMs=600000, trialMs=1000, jogMs=3000;
// Op and Result numeric values are the on-wire protocol and must remain stable.
enum Op : uint8_t { Hello, Poll, Config, Begin, Unlock, Stop, End, Input, Clear, Trial, Bench, Jog, Release };
enum Result : uint8_t { Ok, Occupied, Expired, Denied, BadConfig, Range, Faulted, WrongMode, BadStep };

struct Session {
    uint32_t sid=0, nonce=0, seq=0, created=0;
    std::array<uint32_t,32> ticks{};
    unsigned count=0, head=0;
    bool fresh(const Packet& p,uint32_t now) const;
    void remember(uint32_t tick);
};
struct Step {
    Payload input{};
    uint32_t at=0;
    bool done=false;
    uint16_t id() const { return word(input,6); }
    uint16_t duration() const { return word(input,9); }
};
struct Controller : Motion {
    Tuning tuning{};
    ServoLimits limits{};
    ImuSensor imu{};
    int gyroSign=-1;
    bool keyed=false, outputsApproved=false;
    uint32_t faults=0, first=0, lastUnsafe=0;
    struct Snapshot {
        uint32_t cause=0, at=0;
        uint8_t source=0;
        Wheels request{}, duty{}, speed{};
    } snapshot;
    uint8_t owner=0;
    uint32_t ownerSid=0, lastOwner=0, stamp=0, lastMotionAt=0;
    bool outputPaused=false;
    bool configured=false, unlocked=false, race=false;
    bool autoWarn=false;
    AutoRoute route{};
    uint32_t raceAt=0, trialAt=0;
    uint8_t channel=0, value=0;
    uint16_t highWater=0;
    Step step{};
    Payload cfg{};
    uint32_t hash=0;
    Servos servos{};
    bool holdingGrip=true;

    bool busy() const { return channel!=0; }
    bool leased() const { return unlocked || busy(); }
    bool stopped() const { return still>=stationaryMs && drive==Wheels{} && !busy(); }
    bool lockedStill() const { return !unlocked && stopped(); }
    bool mine(const Packet& p) const { return p.source==owner && p.sid==ownerSid; }
    unsigned raceSeconds(uint32_t now) const;
    bool clearable(uint32_t now) const;
    void stop();
    void pauseMotion(uint32_t now,bool keepUnlocked=false);
    void disconnect(uint8_t port);
    void trip(uint32_t why,uint32_t now);
    void tick(uint32_t now);
    void measure(const Wheels& inc,uint32_t dt,uint32_t now);
    bool priority(const Packet& p,uint32_t now,bool manual) const;
    // Authentication and physical port checks precede this bounded transition.
    bool handle(const Packet& p,uint32_t now,uint32_t random,Packet& ack,bool suppress=false);
    void status(Packet& ack,uint32_t now) const;
private:
    // At most two challenges per physical port. No HELLO may evict an existing owner.
    Session sessions[2][2]{};
    unsigned invalidInputs=0, badSamples=0;
    bool testBlocked=false;
    uint16_t restartStep=0;
    uint32_t lastSampleOk=0;
    bool sampleOk=false;
    Result apply(const Packet& p,uint32_t now);
    Result input(const Payload& p,uint32_t now);
    Result routeInput(const Payload& p,uint32_t now);
    Result test(const Payload& p,bool wheel,uint32_t now);
};
} // namespace DriverBoard

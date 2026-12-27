#pragma once
#include <array>
#include <cstdint>

namespace DriverBoard {
// Logical order throughout: LF, RF, LB, RB. Positive is forward at the tyre.
using Wheels = std::array<int,4>;
constexpr int countsPerTurn = 13 * 32 * 4; // provisional until measured
constexpr int jogDuty = 15;
constexpr uint32_t sampleDeadlineMs=60, stationaryMs=60;
enum Fault : uint32_t {
    Link=1, Rx=2, Encoder=4, Deadline=8, Power=16, Pins=32,
    Init=64, Reset=128, Clock=256, Reversal=512, Timeout=1024, Imu=2048, Servo=4096
};
int32_t delta(uint32_t current,uint32_t previous,bool narrow);
float integrateDuty(float base,float increment,float low,float high,float limit,float& integral);

struct FeedForward {
    float start=0, perRpm=0;  // duty percentage points, points/RPM
};
struct WheelGains {
    FeedForward positive{}, negative{};
    float kp=0, ki=0;        // points/RPM, points/(RPM s)
    float rise=0, fall=0;    // points/s, by magnitude
};
struct HeadingGains {
    float angle=0, rate=0;   // yaw command percentage points/deg, points/(deg/s)
};
struct Tuning {
    Wheels motorSign{1,1,1,1}, encoderSign{1,1,1,1};
    Wheels counts{countsPerTurn,countsPerTurn,countsPerTurn,countsPerTurn};
    float minTrackableRpm=3, stillRpm=2, maxHeadingErrorDeg=30;
    uint32_t stallGraceMs=200;
    Wheels minDriveDuty{10,10,10,15}; // provisional, verify against the installed motors
    uint32_t stallConfirmMs=1200, opposedConfirmMs=400;
    Wheels maxCountsPerMs{20,20,20,20};
    std::array<WheelGains,4> wheel{};
    int maxDuty=0, maxRpm=0;
    uint32_t reverseMs=0, reverseTimeoutMs=0;
    unsigned reverseSamples=0;
    HeadingGains pd{}, lqr{};
    float maxCorrection=0, settledDps=0;
    uint32_t settleMs=0, holdMs=0;
    // Dedicated spin mode: clockwise yaw-rate target and field-frame translation budget.
    float spinRateDps=90, spinKp=0.40f, spinKi=1.00f;
    float spinLimit=55, spinTranslate=20;
    bool calibrated=false;
    bool singlePhaseLB=false; // LB reports speed magnitude, and uses feed-forward only

    bool sensorsValid() const;
    bool valid(bool useLqr) const;
};

struct Motion {
    Wheels drive{}, wanted{}, rpm{}; // signed duty %, target RPM (jog: duty %), measured RPM
    std::array<uint32_t,4> counter{}; // corrected encoder position modulo 2^32
    unsigned still=0;
    bool rejectedSample=false;
    bool spinActive=false;
    float headingErrorDeg=0, yawCorrection=0, yawCommand=0;
    float spinAngleDeg=0, spinIntegral=0;
    void stop();
    void command(int forward,int right,int yaw,int translationLimit,int rotationLimit,bool lqr);
    void holdRouteHeading(float degrees,const Tuning& tuning);
    void setSpin(bool on);
    void commandSpin(int forward,int translationLimit);
    void jog(unsigned wheel); // one-based, positive direction only
    uint32_t sample(const Wheels& increments,uint32_t dt,uint32_t now,
                    float yawRateDps,const Tuning& tuning);

private:
    struct Loop {
        float integral=0, amplitude=0;
        uint32_t silent=0, opposed=0, responseMs=0;
        int responseCounts=0;
        int responseTarget=0;
        uint32_t underDriveMs=0;
        void resetResponse() {
            silent=opposed=responseMs=underDriveMs=0;
            responseCounts=responseTarget=0;
        }
        int lastSign=0;
        bool off=false, reversing=false;
        uint32_t offAt=0, reverseAt=0;
        uint32_t quietMs=0;
    };
    std::array<Loop,4> loop{};
    int f=0, r=0, w=0, translate=0, rotate=0;
    bool useLqr=false;
    unsigned jogWheel=0;
    uint32_t settled=0, held=0;

    void resetHeading();
    void targets(uint32_t dt,float rate,const Tuning& tuning);
    void targetsSpin(uint32_t dt,float rate,const Tuning& tuning);
    uint32_t update(unsigned i,float speed,bool quiet,uint32_t dt,uint32_t now,
                    const Tuning& tuning);
};
} // namespace DriverBoard

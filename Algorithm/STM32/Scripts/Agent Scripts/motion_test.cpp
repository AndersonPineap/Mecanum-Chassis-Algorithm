#include "check.hpp"
#include "synthetic.hpp"
#include <cmath>
#include <limits>

using namespace DriverBoard;
namespace {
struct Rig : Motion {
    Tuning t=syntheticTuning();
    uint32_t now=0;
    uint32_t sample(Wheels d={},float rate=0,uint32_t dt=20) {
        now+=dt;
        return Motion::sample(d,dt,now,rate,t);
    }
};
void checkCalibration() {
    Tuning t;
    CHECK(t.sensorsValid() && !t.valid(false) && !t.valid(true));
    Rig a;
    CHECK(a.t.valid(false) && a.t.valid(true));
    a.t.lqr={};
    CHECK(a.t.valid(false) && !a.t.valid(true));
    a.command(50,0,0,100,100,true);
    CHECK(a.sample()==Init && a.drive==Wheels{});
    a.t.pd.rate=std::numeric_limits<float>::infinity();
    CHECK(!a.t.valid(false));
    a.t=syntheticTuning();
    a.t.wheel[2].negative.start=a.t.maxDuty;
    CHECK(!a.t.valid(false));
    a.t=syntheticTuning();
    a.t.encoderSign[0]=0;
    CHECK(a.sample()==Init);
    a.t=syntheticTuning();
    a.t.maxCountsPerMs[0]=1000;
    CHECK(!a.t.sensorsValid());
}
void checkMeasurements() {
    for(bool narrow:{false,true}) {
        const auto last=narrow?0xffffu:UINT32_MAX;
        CHECK(delta(2,last-1,narrow)==4 && delta(last-1,2,narrow)==-4);
    }
    CHECK(delta(0x80000000,0,false)==INT32_MIN && delta(0x8000,0,true)==-32768);
    Rig a;
    a.t.encoderSign={1,-1,-1,1};
    a.t.counts={1000,2000,3000,4000};
    CHECK(!a.sample({3,6,-9,-12},0,30));
    CHECK(a.rpm==Wheels{6,-6,6,-6});
    CHECK(a.counter[1]==UINT32_MAX-5);
    CHECK(!a.still);
    for(int i=0;i<3;++i) CHECK(!a.sample());
    CHECK(a.still==stationaryMs);
    CHECK(a.sample({0,0,460,0})==Encoder && a.still==0);
    CHECK(a.sample({INT32_MIN,0,0,0})==Encoder);
    CHECK(a.sample({},0,0)==Deadline);
    CHECK(!a.sample({},0,sampleDeadlineMs-1));
    CHECK(a.sample({},0,sampleDeadlineMs)==Deadline);
}
void checkMix() {
    Rig a;
    auto mix=[&](int f,int r,int w,int speed=100,int yaw=100) {
        a.command(f,r,w,speed,yaw,false);
        CHECK(!a.sample());
        return a.wanted;
    };
    CHECK(mix(10,0,0)==Wheels{10,10,10,10});
    CHECK(mix(0,10,0)==Wheels{10,-10,-10,10});
    CHECK(mix(0,0,10)==Wheels{10,-10,10,-10});
    CHECK(mix(50,50,50)==Wheels{100,-33,33,33});
    CHECK(std::abs(a.yawCommand-33.3333f)<0.001f);
    CHECK(mix(60,80,0,50)==Wheels{70,-10,-10,70});
    CHECK(mix(0,0,-70,50,20)==Wheels{-20,20,-20,20});
    CHECK(mix(100,0,0)==Wheels{100,100,100,100});
    CHECK(mix(50,50,0)==Wheels{100,0,0,100});
    CHECK(!a.drive[1] && !a.drive[2]);
    a.command(0,0,0,50,20,false);
    CHECK(a.drive==Wheels{} && a.wanted==Wheels{});
    for(int f=-100;f<=100;f+=10)
        for(int r=-100;r<=100;r+=10)
            for(int w=-100;w<=100;w+=10) {
                Rig b;
                b.command(f,r,w,100,100,false);
                CHECK(!b.sample());
                for(int rpm:b.wanted) CHECK(std::abs(rpm)<=100);
            }
}
void checkJog() {
    for(unsigned wheel=1;wheel<=4;++wheel) {
        Rig a;
        a.t=Tuning{};
        for(int n=1;n<=20;++n) {
            a.jog(wheel);
            CHECK(!a.sample());
            for(unsigned i=0;i<4;++i)
                CHECK(a.drive[i]==(i+1==wheel?(n<15?n:15):0));
        }
        CHECK(!a.still);
        a.jog(5);
        CHECK(a.drive==Wheels{});
    }
}
void checkFeedback() {
    Rig a;
    a.jog(4);
    CHECK(!a.sample());
    for(int i=0;i<14+69;++i) CHECK(!a.sample());
    CHECK(a.sample()==Encoder && a.drive==Wheels{});
    a.jog(1);
    for(int i=0;i<10;++i) CHECK(!a.sample({6,0,0,0}));
    for(int i=0;i<19;++i) CHECK(!a.sample({-6,0,0,0}));
    CHECK(a.sample({-6,0,0,0})==Encoder);
    CHECK(a.drive==Wheels{} && !a.sample() && a.drive==Wheels{});
}
void checkLowSpeedAndSinglePhase() {
    for(int target : {1,2}) {
        Rig a;
        a.t.counts.fill(3000); // One count per 20 ms per RPM.
        a.t.wheel[0].positive.start=12;
        a.command(target,0,0,100,100,false);
        for(int i=0;i<150;++i) CHECK(!a.sample({target,target,target,target}));
        CHECK(a.drive[0]>=a.t.minDriveDuty[0]);
    }
    Rig a;
    a.t.singlePhaseLB=true;
    a.t.counts={3000,3000,443,3000};
    a.command(-30,0,0,100,100,false);
    for(int i=0;i<160;++i) CHECK(!a.sample({-30,-30,4,-30}));
    CHECK(a.drive[2]<0 && a.rpm[2]>0);
}
void checkSpeedLoop() {
    float integral=0;
    for(int i=0;i<150;++i) CHECK(integrateDuty(25,1,19,20,20,integral)==20);
    CHECK(integral==0 && integrateDuty(15,-1,19,20,20,integral)==19);
    CHECK(integrateDuty(-20,-1,0,1,20,integral)==0);
    Rig a;
    a.t.counts.fill(3000); // 1 RPM per count at 20 ms
    a.command(100,0,0,100,100,false);
    CHECK(!a.sample({},0,32) && a.drive==Wheels{2,2,2,2});
    for(int i=0;i<50;++i) {
        CHECK(!a.sample({1,1,1,1}));
        for(int v:a.drive) CHECK(v<=a.t.maxDuty);
    }
    CHECK(a.drive[0]==a.t.maxDuty);
    // No accumulated windup at the upper bound. Only LF runs too fast.
    CHECK(!a.sample({120,1,1,1}));
    CHECK(a.drive==Wheels{46,50,50,50});
    for(int i=0;i<20;++i) CHECK(!a.sample({120,100,100,100}));
    CHECK(a.drive[0]<a.drive[1]);
    a.stop();
    CHECK(a.drive==Wheels{} && !a.still);
    a.command(100,0,0,100,100,false);
    CHECK(!a.sample() && a.drive==Wheels{2,2,2,2});
    Rig b;
    b.t.counts.fill(3000);
    b.command(0,20,0,100,100,false);
    for(int i=0;i<12;++i) CHECK(!b.sample({20,-20,-20,20}));
    CHECK(b.drive==Wheels{10,-13,-13,10}); // direction-specific feed-forward
    for(int i=0;i<20;++i) CHECK(!b.sample({10,-20,-20,20}));
    CHECK(b.drive==Wheels{14,-13,-13,10}); // +2 P and +1.6 I on LF only
    b.command(0,0,0,100,100,false);
    b.command(0,20,0,100,100,false);
    for(int i=0;i<12;++i) CHECK(!b.sample({20,-20,-20,20}));
    CHECK(b.drive==Wheels{10,-13,-13,10});
}
void checkReversal() {
    Rig a;
    a.now=UINT32_MAX-70;
    a.command(60,0,0,100,100,false);
    CHECK(!a.sample());
    a.command(0,60,0,100,100,false);
    CHECK(!a.sample({4,4,4,4}) && a.drive==Wheels{4,0,0,4});
    // RF has three quiet samples before minimum dwell. LB is still rolling.
    for(int i=0;i<3;++i) {
        CHECK(!a.sample({3,0,5,3}));
        CHECK(!a.drive[1] && !a.drive[2] && a.drive[0]>0 && a.drive[3]>0);
    }
    CHECK(!a.sample() && a.drive[1]==-2 && !a.drive[2]);
    CHECK(!a.sample() && !a.drive[2]);
    CHECK(!a.sample() && a.drive[2]==-2);
    // A zero command in between directions must not bypass the interlock.
    a.command(0,0,0,100,100,false);
    a.command(0,-60,0,100,100,false);
    CHECK(!a.sample() && a.drive==Wheels{});
    for(int i=1;i<20;++i) CHECK(!a.sample({3,0,0,0}));
    CHECK(a.sample({3,0,0,0})==Reversal && a.drive==Wheels{});
    Rig b;
    b.t.wheel[0].rise=5; // ten cycles per percentage point
    b.command(60,0,0,100,100,false);
    for(int i=0;i<10;++i) CHECK(!b.sample());
    CHECK(b.drive[0]==1);
    b.command(-60,0,0,100,100,false);
    for(int i=0;i<14;++i) CHECK(!b.sample());
    CHECK(b.drive[0]==-1);
}
void checkHeading() {
    for(bool lqr:{false,true}) {
        Rig a;
        a.command(30,0,10,100,100,lqr);
        CHECK(!a.sample({},40) && a.wanted==Wheels{40,20,40,20});
        a.command(30,0,0,100,100,lqr);
        CHECK(!a.sample({},40) && !a.yawCorrection);
        for(int i=0;i<3;++i) CHECK(!a.sample() && !a.yawCorrection);
        CHECK(!a.sample({},10));
        CHECK(std::abs(a.headingErrorDeg-0.2f)<0.001f);
        CHECK(std::abs(a.yawCorrection+(lqr?5.4f:2.7f))<0.001f);
        CHECK(!a.sample({},80) && a.yawCorrection==-10);
        a.command(30,0,0,100,4,lqr);
        CHECK(!a.sample({},-80) && a.yawCorrection==4);
        a.command(0,0,0,100,100,lqr);
        CHECK(!a.sample({},80) && !a.yawCorrection && !a.headingErrorDeg && a.drive==Wheels{});
        a.command(0,30,0,100,100,lqr);
        CHECK(a.sample({},std::numeric_limits<float>::quiet_NaN())==Imu);
        CHECK(a.drive==Wheels{});
    }
}
void checkSpin() {
    Rig a;
    a.t.counts.fill(3000);
    a.setSpin(true);
    CHECK(a.spinActive && a.drive==Wheels{});
    a.commandSpin(0,100);
    CHECK(!a.sample({},0));
    CHECK(a.wanted[0]>0 && a.wanted[2]>0 && a.wanted[1]<0 && a.wanted[3]<0);
    CHECK(a.wanted[0]==a.wanted[2] && a.wanted[1]==a.wanted[3] && a.wanted[0]==-a.wanted[1]);

    Rig b;
    b.t.counts.fill(3000);
    b.setSpin(true);
    b.commandSpin(0,100);
    float rate=0;
    for(int n=0;n<200;++n) {
        Wheels inc;
        for(unsigned i=0;i<4;++i) inc[i]=b.wanted[i]/2;
        CHECK(!b.sample(inc,rate));
        rate=0.8f*rate+0.4f*b.yawCommand;
    }
    CHECK(std::abs(rate-b.t.spinRateDps)<1.0f);

    Rig c;
    c.t.counts.fill(3000);
    c.setSpin(true);
    c.commandSpin(100,100);
    for(int n=0;n<50;++n) CHECK(!c.sample({},90));
    CHECK(std::abs(c.spinAngleDeg-90)<0.01f);
    const float fb=(c.wanted[0]+c.wanted[1]+c.wanted[2]+c.wanted[3])/4.0f;
    const float rb=(c.wanted[0]+c.wanted[3]-c.wanted[1]-c.wanted[2])/4.0f;
    CHECK(std::abs(fb)<0.6f && std::abs(rb+20)<0.6f);
    for(int v:c.wanted) CHECK(std::abs(v)<=c.t.maxRpm);
    CHECK(c.drive!=Wheels{});
    c.commandSpin(0,100);
    c.setSpin(false);
    CHECK(!c.spinActive && c.drive==Wheels{});
    c.command(10,0,0,100,100,false);
    CHECK(!c.spinActive && !c.sample({}));
}

void checkClosedLoop() {
    // A quantised first-order plant with unequal wheel gains and coasting inertia.
    Rig a;
    a.t.counts.fill(3000);
    float speed[4]{};
    const float load[]={0.90f,1.05f,0.95f,1.10f};
    for(int direction:{1,-1}) {
        a.command(direction*40,direction*20,0,100,100,false);
        for(int n=0;n<240;++n) {
            Wheels inc;
            for(unsigned i=0;i<4;++i) inc[i]=int(std::round(speed[i]));
            CHECK(!a.sample(inc));
            for(unsigned i=0;i<4;++i) {
                const int duty=a.drive[i];
                const float freeRpm=duty>5?(duty-5)*4.0f:duty<-7?(duty+7)/0.3f:0;
                speed[i]+=0.3f*(load[i]*freeRpm-speed[i]);
            }
        }
        for(unsigned i=0;i<4;++i)
            CHECK(std::abs(speed[i]-direction*((i==0 || i==3)?60:20))<3);
    }
    // Synthetic K and plant from test_yaw_lqr.py. Inject a clockwise impulse.
    Rig b;
    b.t.lqr={1.3164884f,0.26685828f};
    b.command(40,0,0,100,100,true);
    for(int n=0;n<3;++n) CHECK(!b.sample());
    float rate=10;
    for(int n=0;n<200;++n) {
        CHECK(!b.sample({20,20,20,20},rate));
        rate=0.8f*rate+0.4f*b.yawCommand;
        if(!n) CHECK(b.yawCommand<0);
    }
    CHECK(std::abs(b.headingErrorDeg)<0.001f && std::abs(rate)<0.005f);
}
}
int main() {
    checkCalibration();
    checkMeasurements();
    checkMix();
    checkJog();
    checkFeedback();
    checkLowSpeedAndSinglePhase();
    checkSpeedLoop();
    checkReversal();
    checkHeading();
    checkSpin();
    checkClosedLoop();
}

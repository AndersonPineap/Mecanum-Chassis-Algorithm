#include "motion.hpp"
#include <algorithm>
#include <cmath>

namespace DriverBoard {
namespace {
constexpr uint32_t periodMs=20;
constexpr int countMargin=4;

bool positive(float x) { return std::isfinite(x) && x>0; }
bool polarity(int x) { return x==1 || x==-1; }
bool validFeed(const FeedForward& feed,int dutyLimit,int rpmLimit) {
    return feed.start>=0 && feed.start<dutyLimit && positive(feed.perRpm)
           && feed.start+feed.perRpm*rpmLimit<=1.1f*dutyLimit;
}
}

int32_t delta(uint32_t current,uint32_t previous,bool narrow) {
    const uint32_t mask=narrow ? 0xffffu : UINT32_MAX;
    const uint32_t d=(current-previous)&mask;
    return d<=mask/2 ? int32_t(d) : -1-int32_t(mask-d);
}

float integrateDuty(float base,float increment,float low,float high,float limit,float& integral) {
    const float output=base+integral;
    const float reachable=increment>=0 ? std::min(increment,std::max(0.0f,high-output))
                                       : std::max(increment,std::min(0.0f,low-output));
    integral=std::clamp(integral+reachable,-limit,limit);
    return std::clamp(base+integral,low,high);
}
bool Tuning::sensorsValid() const {
    if(!positive(stillRpm)) return false;
    // No accepted sample may reach half the 16-bit counter range.
    for(unsigned i=0;i<4;++i)
        if(!polarity(motorSign[i]) || !polarity(encoderSign[i]) || counts[i]<=0 ||
           minDriveDuty[i]<1 || minDriveDuty[i]>100 || maxCountsPerMs[i]<=0 || maxCountsPerMs[i]>((32767-countMargin)*7/8)/int(sampleDeadlineMs))
            return false;
    return true;
}
bool Tuning::valid(bool useLqr) const {
    const auto& k=useLqr?lqr:pd;
    if(!positive(minTrackableRpm) || !positive(maxHeadingErrorDeg) || maxHeadingErrorDeg>180 ||
       stallConfirmMs<1200 || opposedConfirmMs<400 || !calibrated || !sensorsValid() || maxDuty<1 || maxDuty>100 || maxRpm<=0 ||
       !reverseMs || reverseSamples<3 || reverseTimeoutMs<=sampleDeadlineMs ||
       reverseMs>=reverseTimeoutMs-sampleDeadlineMs ||
       reverseSamples>(reverseTimeoutMs-sampleDeadlineMs-1)/periodMs ||
       !positive(maxCorrection) || maxCorrection>100 || !positive(settledDps) ||
       !settleMs || !holdMs || settleMs>UINT32_MAX-sampleDeadlineMs ||
       holdMs>UINT32_MAX-sampleDeadlineMs || !positive(k.angle) || !positive(k.rate) ||
       !positive(spinRateDps) || !positive(spinKp) || !positive(spinKi) ||
       !std::isfinite(spinLimit) || spinLimit<1 || spinLimit>100 ||
       !std::isfinite(spinTranslate) || spinTranslate<0 || spinTranslate>100 ||
       1.415f*spinTranslate>=spinLimit || spinLimit+1.415f*spinTranslate>100 ||
       !std::isfinite(k.angle*(2.0f*(holdMs+sampleDeadlineMs))+k.rate*2000)) return false;
    for(unsigned i=0;i<4;++i) {
        const auto& g=wheel[i];
        if(minDriveDuty[i]>maxDuty || maxRpm>60000*maxCountsPerMs[i]/counts[i] ||
           !validFeed(g.positive,maxDuty,maxRpm) || !validFeed(g.negative,maxDuty,maxRpm) ||
           !positive(g.kp) || !positive(g.ki) || !positive(g.rise) || !positive(g.fall))
            return false;
    }
    return true;
}

void Motion::resetHeading() {
    headingErrorDeg=yawCorrection=0;
    settled=held=0;
}
void Motion::stop() {
    if(drive!=Wheels{}) still=0;
    drive=wanted={};
    f=r=w=0;
    yawCommand=0;
    jogWheel=0;
    spinActive=false;
    spinAngleDeg=spinIntegral=0;
    resetHeading();
    // Retain direction and the de-energised interval across zero/stop/start.
    for(auto& l:loop) {
        l.integral=l.amplitude=0;
        l.resetResponse();
        l.reversing=false;
    }
}
void Motion::command(int forward,int right,int yaw,int translationLimit,int rotationLimit,bool lqr) {
    if(spinActive) setSpin(false);
    if(jogWheel || (!forward && !right && !yaw)) stop();
    f=std::clamp(forward,-100,100);
    r=std::clamp(right,-100,100);
    w=std::clamp(yaw,-100,100);
    translate=std::clamp(translationLimit,0,100);
    rotate=std::clamp(rotationLimit,0,100);
    if(w || (!f && !r) || useLqr!=lqr) resetHeading();
    useLqr=lqr;
}
void Motion::holdRouteHeading(float degrees,const Tuning& t) {
    // The route integrates yaw through the stop between legs. Keep its original reference.
    headingErrorDeg=std::clamp(degrees,-t.maxHeadingErrorDeg,t.maxHeadingErrorDeg);
    settled=t.settleMs;
    held=0;
}
void Motion::setSpin(bool on) {
    if(on==spinActive) return;
    stop();
    spinActive=on;
}
void Motion::commandSpin(int forward,int translationLimit) {
    if(!spinActive) setSpin(true);
    // Zero forward must keep the spin running, so this path never calls stop().
    f=std::clamp(forward,-100,100);
    r=w=0;
    translate=std::clamp(translationLimit,0,100);
    rotate=100;
    useLqr=false;
}
void Motion::jog(unsigned wheel) {
    if(wheel==0 || wheel>4) { stop(); return; }
    if(jogWheel!=wheel) stop();
    jogWheel=wheel;
}

void Motion::targets(uint32_t dt,float rate,const Tuning& t) {
    wanted={};
    if(jogWheel) { wanted[jogWheel-1]=jogDuty; return; }
    if(!f && !r && !w) return;

    // Body frame: positive forwards, right, clockwise. The phone already applied its curve.
    float forward=float(f), right=float(r);
    const float length=std::sqrt(float(f*f+r*r));
    if(length>translate) {
        forward*=translate/length;
        right*=translate/length;
    }
    float yaw=float(std::clamp(w,-rotate,rotate));
    if(w || !length || !translate || held>=t.holdMs) {
        resetHeading();
    } else if(settled<t.settleMs) {
        // Take a new relative reference after manual rotation settles.
        settled=std::abs(rate)<=t.settledDps ? settled+dt : 0;
    } else {
        held+=dt;
        const auto& k=useLqr?t.lqr:t.pd;
        const float limit=std::min(float(rotate),t.maxCorrection);
        const float errorLimit=std::min(t.maxHeadingErrorDeg,limit/k.angle);
        const float candidate=std::clamp(headingErrorDeg+rate*(0.001f*dt),-errorLimit,errorLimit);
        const float previous=-k.angle*headingErrorDeg-k.rate*rate;
        const float next=-k.angle*candidate-k.rate*rate;
        // Freeze accumulation that pushes an already saturated output further out.
        if(std::abs(next)<=limit || std::abs(next)<=std::abs(previous)) headingErrorDeg=candidate;
        yaw=yawCorrection=std::clamp(-k.angle*headingErrorDeg-k.rate*rate,-limit,limit);
    }
    const float mixed[]={forward+right+yaw,forward-right-yaw,
                         forward-right+yaw,forward+right-yaw};
    float peak=100;
    for(float v:mixed) peak=std::max(peak,std::abs(v));
    yawCommand=yaw*100/peak;
    for(unsigned i=0;i<4;++i) wanted[i]=int(std::round(mixed[i]*t.maxRpm/peak));
}

void Motion::targetsSpin(uint32_t dt,float rate,const Tuning& t) {
    // Gyro is clockwise positive. Integrate the current heading relative to mode entry.
    spinAngleDeg+=rate*(0.001f*dt);
    if(spinAngleDeg>180) spinAngleDeg-=360;
    else if(spinAngleDeg<-180) spinAngleDeg+=360;
    const float error=t.spinRateDps-rate;
    spinIntegral=std::clamp(spinIntegral+t.spinKi*error*(0.001f*dt),0.0f,t.spinLimit);
    const float spin=std::clamp(t.spinKp*error+spinIntegral,0.0f,t.spinLimit);
    const float forward=float(f)*t.spinTranslate/100.0f;
    const float rad=spinAngleDeg*0.017453292f;
    // Express the fixed field-frame forward command in the rotating body frame.
    const float fb=forward*std::cos(rad);
    const float rb=-forward*std::sin(rad);
    const float mixed[]={fb+rb+spin,fb-rb-spin,fb-rb+spin,fb+rb-spin};
    float peak=100;
    for(float v:mixed) peak=std::max(peak,std::abs(v));
    yawCommand=spin*100/peak;
    for(unsigned i=0;i<4;++i) wanted[i]=int(std::round(mixed[i]*t.maxRpm/peak));
}

uint32_t Motion::update(unsigned i,float speed,bool quiet,uint32_t dt,uint32_t now,
                        const Tuning& t) {
    auto& l=loop[i];
    const int sign=(wanted[i]>0)-(wanted[i]<0);
    // A free wheel can also be pushed backwards while another wheel is driven.
    const bool unsignedSpeed=t.singlePhaseLB && i==2;
    if(!unsignedSpeed && !drive[i] && !quiet && sign*speed<0 && l.lastSign!=-sign) {
        l.lastSign=-sign;
        l.off=false;
    }
    const bool opposite=sign && l.lastSign==-sign;
    if(!sign || opposite) {
        drive[i]=0;
        l.integral=l.amplitude=0;
        if(!l.off) { l.off=true; l.offAt=now; l.quietMs=0; }
        else l.quietMs=quiet?std::min(l.quietMs+dt,t.reverseSamples*periodMs):0;
        if(!sign) { l.reversing=false; return 0; }
        if(!l.reversing) { l.reversing=true; l.reverseAt=now; }
        if(now-l.reverseAt>=t.reverseTimeoutMs) return Reversal;
        if(now-l.offAt<t.reverseMs || l.quietMs<t.reverseSamples*periodMs) return 0;
        l.lastSign=0; // allow a sub-percent ramp to accumulate after the interlock
    }
    l.reversing=false;
    // Bound each ramp to one nominal step even after a delayed sample.
    const float step=0.001f*std::min(dt,periodMs);
    if(jogWheel) {
        l.amplitude=std::min(float(jogDuty),l.amplitude+50*step);
    } else {
        const auto& g=t.wheel[i];
        const auto& ff=sign>0?g.positive:g.negative;
        const float target=float(std::abs(wanted[i]));
        const float error=unsignedSpeed?0.0f:target-sign*speed;
        if(unsignedSpeed) l.integral=0;
        const float base=ff.start+ff.perRpm*target+g.kp*error;
        if(!std::isfinite(base)) return Init;
        const float lo=std::max(0.0f,l.amplitude-g.fall*step);
        const float hi=std::min(float(t.maxDuty),l.amplitude+g.rise*step);
        // Stop accumulating into saturation. An error driving back into range can unwind.
        l.amplitude=integrateDuty(base,g.ki*error*(0.001f*dt),lo,hi,float(t.maxDuty),l.integral);
    }
    if(!std::isfinite(l.amplitude)) return Init;
    drive[i]=sign*int(std::round(l.amplitude));
    if(drive[i]) { l.lastSign=sign; l.off=false; }
    return 0;
}

uint32_t Motion::sample(const Wheels& inc,uint32_t dt,uint32_t now,float rate,const Tuning& t) {
    auto reject=[this](Fault reason)->uint32_t { stop(); still=0; return reason; };
    rejectedSample=false;
    if(!dt || dt>=sampleDeadlineMs) {
        rejectedSample=true;
        return reject(Deadline);
    }
    if(!t.sensorsValid()) return reject(Init);
    if(spinActive || f || r || w) {
        if(!t.valid(useLqr)) return reject(Init);
        if(!std::isfinite(rate) || std::abs(rate)>2000) return reject(Imu);
    }
    for(unsigned i=0;i<4;++i) {
        const int expected=t.maxCountsPerMs[i]*int(dt);
        const int bound=expected+std::max(8,expected/7);
        if(inc[i]>bound || inc[i]<-bound) {
            rejectedSample=true;
            return reject(Encoder);
        }
    }
    bool stationary=drive==Wheels{}, responseFault=false;
    float speed[4];
    for(unsigned i=0;i<4;++i) {
        const int d=inc[i]*t.encoderSign[i];
        counter[i]+=uint32_t(d);
        speed[i]=float(d)*60000/(float(t.counts[i])*dt);
        rpm[i]=int(std::round(speed[i]));
        stationary&=std::abs(speed[i])<=t.stillRpm;
        auto& l=loop[i];
        if(std::abs(drive[i])<t.minDriveDuty[i]) {
            l.resetResponse();
            continue;
        }
        const int direction=drive[i]>0?1:-1;
        const int target=wanted[i];
        if(std::abs(target-l.responseTarget)>std::max(3,std::abs(l.responseTarget)/3))
            l.resetResponse();
        l.responseTarget=target;
        if(l.underDriveMs<t.stallGraceMs) l.underDriveMs+=dt;
        else if(jogWheel || std::abs(target)>=t.minTrackableRpm) {
            l.responseCounts+=(t.singlePhaseLB && i==2)?std::abs(d):direction*d;
            l.responseMs+=dt;
            if(l.responseMs>=200) {
                const float response=60000.0f*l.responseCounts/(t.counts[i]*l.responseMs);
                const float required=jogWheel?3.0f:std::clamp(0.3f*std::abs(target),1.0f,3.0f);
                l.silent=response<required ? l.silent+l.responseMs : 0;
                l.responseCounts=0;
                l.responseMs=0;
            }
        } else {
            l.responseMs=l.silent=0;
            l.responseCounts=0;
        }
        l.opposed=!(t.singlePhaseLB && i==2) && direction*speed[i]<=-8 ? l.opposed+dt : 0;
        responseFault|=l.silent>=t.stallConfirmMs || l.opposed>=t.opposedConfirmMs;
    }
    if(responseFault) return reject(Encoder);
    if(spinActive) targetsSpin(dt,rate,t);
    else targets(dt,rate,t);
    for(unsigned i=0;i<4;++i) {
        const auto fault=update(i,speed[i],std::abs(speed[i])<=t.stillRpm,dt,now,t);
        if(fault) return reject(Fault(fault));
    }
    still=stationary && drive==Wheels{} ? std::min(stationaryMs,still+dt) : 0;
    return 0;
}
} // namespace DriverBoard

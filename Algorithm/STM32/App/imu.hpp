#pragma once
#include <array>
#include <cstdint>

namespace DriverBoard {
// MPU-6050 / MPU-6500, FS_SEL=1. All times refer to the same uint32_t ms clock.
// These plausibility thresholds require verification with the mounted sensor.
class ImuSensor {
public:
    static constexpr uint32_t timeoutMs=100, confirmedMs=200, calibrationGapMs=35, startupMs=3000, calibrationMs=12000;
    static constexpr unsigned zeroSamples=100;
    static constexpr float countsPerDps=65.5f;

    bool fresh(uint32_t now) const { return received && now-last<timeoutMs; }
    static bool expired(uint32_t now,bool stream) {
        return now>=calibrationMs || (now>=startupMs && !stream);
    }
    bool ready(uint32_t now) const {
        return count==zeroSamples && !suspect && fresh(now);
    }
    bool failed(uint32_t now) const {
        return invalid || (qualified ? now-last>=confirmedMs : !ready(now) && expired(now,fresh(now)));
    }
    void service(uint32_t now) {
        if(qualified && !invalid && now-last>=confirmedMs) invalidate();
    }
    float rate() const { return filtered; } // clockwise positive, deg/s
    float bias() const { return offset/countsPerDps; }
    uint32_t stamp() const { return last; }
    unsigned progress() const { return count; }

    void invalidate() {
        count=0;
        offset=filtered=0;
        invalid=true;
    }

    // A bad reading before the first zero only restarts qualification. The
    // original startup deadline still applies. A transient runtime error pauses output.
    void rejectReading() {
        if(qualified && !invalid) { suspect=true; return; }
        count=0;
        offset=filtered=0;
    }

    void sample(uint32_t now,int16_t rawZ,bool stationary,int sign) {
        const uint32_t dt=now-last;
        if(sign!=1 && sign!=-1) { invalidate(); return; }
        if(rawZ>=32760 || rawZ<=-32760 ||
           (count && (dt==0 || (count<zeroSamples && dt>=calibrationGapMs)))) {
            rejectReading();
            return;
        }
        service(now);
        last=now;
        received=true;
        suspect=false;
        if(dt>=timeoutMs) filtered=0;
        if(count<zeroSamples) {
            // Require consecutive quiet samples. Reject motion, excessive bias
            // (10 deg/s) or >1 deg/s peak-to-peak variation during calibration.
            if(!count) low=high=rawZ;
            if(rawZ<low) low=rawZ;
            if(rawZ>high) high=rawZ;
            if(!stationary || rawZ < -655 || rawZ>655 || high-low>65) {
                count=0;
                offset=0;
                return;
            }
            offset+=(rawZ-offset)/float(++count);
            if(count==zeroSamples) { qualified=true; invalid=false; }
            return;
        }
        const float value=sign*(rawZ-offset)/countsPerDps;
        filtered+=(value-filtered)*(float(dt)/(10.0f+float(dt)));
    }

    // Burst from INT_STATUS (0x3a) to GYRO_ZOUT_L (0x48), inclusive.
    // A stationary yaw axis alone can legitimately repeat the same value.
    using Burst=std::array<uint8_t,15>;
    void observe(uint32_t now,const Burst& data,bool stationary,int sign) {
        // Never advance the deadline on a frozen complete six-axis + temp burst,
        // even when DATA_RDY is stuck high.
        if(!(data[0]&1) || data==prior) return;
        if(data[0]!=1) {
            rejectReading();
            return;
        }
        prior=data;
        auto word=[&data](unsigned index) {
            const int u=(int(data[index])<<8)|data[index+1];
            return int16_t(u>=32768?u-65536:u);
        };
        if(count<zeroSamples) {
            // ±2 g range. Reject free fall, large disturbances and empty reads.
            float g2=0;
            for(unsigned i=1;i<=5;i+=2) {
                const float g=word(i)/16384.0f;
                g2+=g*g;
            }
            stationary=stationary && g2>=0.81f && g2<=1.21f;
        }
        sample(now,word(13),stationary,sign);
    }

private:
    uint32_t last=0;
    unsigned count=0;
    int low=0,high=0;
    bool received=false,invalid=false,qualified=false,suspect=false;
    float offset=0,filtered=0;
    Burst prior{};
};
} // namespace DriverBoard

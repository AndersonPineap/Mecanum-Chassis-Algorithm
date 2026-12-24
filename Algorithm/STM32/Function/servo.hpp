#pragma once
#include <array>
#include <cstdint>

namespace DriverBoard {
using Payload = std::array<uint8_t,16>;
constexpr uint8_t hold=255;
inline uint16_t word(const Payload& p,unsigned i) {
    return uint16_t(p[i] | (unsigned(p[i+1])<<8));
}
inline int signedByte(uint8_t b) { return b<128 ? b : int(b)-256; }

// Zero denotes a channel which has never been enabled. Never emit a default grip pose.
struct Servos {
    std::array<uint16_t,3> us{};
    uint8_t grip=hold;
    static bool valid(const Payload& p) {
        if(p[0]!=1 || p[1]>=16 || p[14] || p[15]) return false;
        for(auto i:{2,4}) if(word(p,i)<1300 || word(p,i)>1700) return false;
        for(auto i:{6,7,12,13}) if(!p[i] || p[i]>100) return false;
        return p[8]<p[9] && p[9]<=180 && p[8]<=p[10] && p[10]<=p[9] &&
               p[8]<=p[11] && p[11]<=p[9] && p[10]!=p[11];
    }
    static uint16_t angle(const Payload& p,unsigned degrees) {
        const unsigned theta=(p[1]&4) ? 180-degrees : degrees;
        return uint16_t(500+(2000*theta+90)/180);
    }
    bool compatible(const Payload& p) const {
        for(unsigned i=0;i<2;++i) if(us[i] && us[i]!=word(p,2+2*i)) return false;
        return grip==hold || (grip>=p[8] && grip<=p[9] && angle(p,grip)==us[2]);
    }
    void axis(const Payload& p,unsigned i,int speed,bool trial=false) {
        if(!speed && !us[i] && !trial) return;
        const int n=word(p,2+i*2);
        const int u=speed*p[6+i]*((p[1]&(1u<<i)) ? -1 : 1);
        // Round the final pulse, including the asymmetric distance either side of neutral.
        us[i]=uint16_t((10000*n-u*(u>=0 ? n-500 : 2500-n)+5000)/10000);
    }
    void claw(const Payload& p,uint8_t target) {
        if(target!=hold) {
            grip=target;
            us[2]=angle(p,target);
        }
    }
    void neutral(const Payload& p) {
        for(unsigned i=0;i<2;++i) if(us[i]) us[i]=word(p,2+2*i);
    }
};

// Physical pulse limits are part of the private vehicle calibration. A phone
// profile may narrow these intervals but can never widen them, even by reversing.
struct ServoLimits {
    std::array<uint16_t,3> minimum{500,500,500}, maximum{2500,2500,2500};
    bool accepts(const Payload& p) const {
        if(!Servos::valid(p)) return false;
        for(unsigned i=0;i<3;++i)
            if(minimum[i]<500 || maximum[i]>2500 || minimum[i]>=maximum[i]) return false;
        for(int sign:{-1,1}) {
            Servos extreme;
            extreme.axis(p,0,sign*100);
            extreme.axis(p,1,sign*100);
            extreme.claw(p,p[sign<0?8:9]);
            for(unsigned i=0;i<3;++i)
                if(extreme.us[i]<minimum[i] || extreme.us[i]>maximum[i]) return false;
        }
        return true;
    }
};
} // namespace DriverBoard

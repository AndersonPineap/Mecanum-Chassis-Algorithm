#include "imu.hpp"
#include "model/check.hpp"
#include <cmath>

using DriverBoard::ImuSensor;

namespace {
void calibrate(ImuSensor& imu,uint32_t start=0,int sign=-1) {
    for(unsigned i=0;i<ImuSensor::zeroSamples;++i) {
        const uint32_t now=start+i*10;
        CHECK(!imu.ready(now));
        imu.sample(now,131,true,sign);
    }
    CHECK(imu.ready(start+990));
    CHECK(!imu.failed(start+990));
    CHECK(imu.bias()==2.0f && imu.rate()==0);
}

void calibration() {
    ImuSensor imu;
    CHECK(!imu.ready(0) && !ImuSensor{}.failed(2999) && ImuSensor{}.failed(3000));
    for(uint32_t i=0;i<1000;i+=10) imu.sample(i,131,false,-1);
    CHECK(!imu.progress());
    imu.sample(1000,50,true,-1);
    imu.sample(1010,120,true,-1);
    CHECK(!imu.progress());
    imu.sample(1020,700,true,-1);
    CHECK(!imu.progress());
    calibrate(imu,1030);
    // The filter uses actual elapsed time. A -20 deg/s sensor change
    // with inverted Z must indicate clockwise rotation.
    imu.sample(2030,-1179,false,-1);
    CHECK(std::fabs(imu.rate()-10)<0.001f);
    imu.sample(2050,-1179,false,-1);
    CHECK(std::fabs(imu.rate()-16.6667f)<0.001f);
    CHECK(imu.ready(2149) && !imu.ready(2150) && !imu.failed(2150));
    imu.sample(2150,131,true,-1);
    CHECK(imu.ready(2150) && imu.rate()==0 && imu.bias()==2);
    CHECK(!imu.failed(2349) && imu.failed(2350));
    imu.service(2350);
    CHECK(!imu.ready(2350) && imu.failed(2350));
    calibrate(imu,2360);
}

void validation() {
    ImuSensor imu;
    imu.sample(10,0,true,0);
    CHECK(imu.failed(10));
    calibrate(imu,20);
    imu.sample(1010,131,false,-1);
    CHECK(!imu.ready(1010) && !imu.failed(1010)); // duplicate timestamp
    imu.sample(1020,131,false,-1);
    CHECK(imu.ready(1020) && imu.bias()==2);
    imu.sample(1030,32767,false,-1);
    CHECK(!imu.ready(1030) && !imu.failed(1030));
    imu.sample(1040,-32768,false,-1);
    CHECK(!imu.ready(1040) && !imu.failed(1040));
    const uint32_t start=UINT32_MAX-999;
    calibrate(imu,start,1);
    imu.sample(0,1441,false,1);
    CHECK(imu.ready(0) && imu.rate()==10);
    imu.sample(2,131,false,1);
    imu.sample(1,131,false,1);
    CHECK(imu.failed(1));
}

void startupRetry() {
    ImuSensor imu;
    for(unsigned i=1;i<=99;++i) imu.sample(10*i,5,true,-1);
    CHECK(imu.progress()==99 && !imu.ready(990));
    imu.sample(1000,32767,true,-1);
    CHECK(!imu.progress() && !imu.ready(1000) && !imu.failed(1000));
    for(unsigned i=1;i<=99;++i) imu.sample(1000+10*i,131,true,-1);
    CHECK(!imu.ready(1990));
    imu.sample(2000,131,true,-1);
    CHECK(imu.ready(2000) && imu.bias()==2.0f);
    imu.rejectReading();
    CHECK(!imu.ready(2001) && !imu.failed(2001));
    ImuSensor late;
    ImuSensor active;
    active.sample(2990,0,false,1);
    CHECK(active.failed(3090) && !active.failed(3089) && !active.failed(3000));
    active.sample(11990,0,false,1);
    CHECK(!active.failed(11999) && active.failed(12000));
    late.rejectReading();
    CHECK(!late.failed(2999) && late.failed(3000));
}

void burst() {
    ImuSensor imu;
    ImuSensor::Burst data{};
    data[0]=1;
    imu.observe(10,data,true,-1);
    CHECK(!imu.progress()); // missing acceleration
    data[5]=0x40;          // 1 g, +Z
    data[13]=0xff;
    data[14]=0x7d;         // -131 counts
    for(unsigned i=0;i<100;++i) {
        data[8]=uint8_t(i);
        imu.observe(20+i*10,data,true,-1);
    }
    CHECK(imu.ready(1010) && imu.bias()==-2.0f);
    auto noData=imu;
    for(unsigned i=0;i<3;++i) imu.observe(1020+i*10,data,false,-1);
    CHECK(imu.stamp()==1010 && !imu.ready(1110) && imu.failed(1210));
    data[0]=0;
    noData.observe(1020,data,false,-1);
    CHECK(noData.stamp()==1010 && !noData.ready(1110) && noData.failed(1210));
    imu.invalidate();
    calibrate(imu,1130);
    data.fill(0xff);
    imu.observe(2130,data,false,-1);
    CHECK(!imu.ready(2130) && !imu.failed(2130));
}
}

int main() {
    calibration();
    validation();
    startupRetry();
    burst();
}

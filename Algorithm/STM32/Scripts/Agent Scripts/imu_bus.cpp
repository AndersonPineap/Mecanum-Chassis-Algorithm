#include "hardware.hpp"
#include "indicators.hpp"
#include "i2c.h"
#include <algorithm>
#include <string>

namespace DriverBoard {
volatile uint32_t ms=0;
uint32_t resetReason=0;
}
namespace {
std::string scenario;
unsigned id,identifications,writes,checks,samples,blocks;
uint8_t config[5]{};
}

int HAL_I2C_Master_Transmit_IT(I2c* dev,unsigned addr,uint8_t* data,unsigned n) {
    CHECK(!disabled && !pinsOwned && !held);
    CHECK(addr==(0x3c<<1));
    dev->ErrorCode=0;
    if(data[0]==0x40) { CHECK(n==17); ++blocks; }
    if(scenario=="oled_nack" || (scenario=="oled_data" && data[0]==0x40))
        dev->ErrorCode=4; // queued successfully, but no ACK
    return scenario=="oled_busy"?1:HAL_OK;
}

int HAL_I2C_Mem_Write_IT(I2c*,unsigned addr,unsigned reg,unsigned width,uint8_t* data,unsigned n) {
    CHECK(addr==(0x68<<1) && width==I2C_MEMADD_SIZE_8BIT);
    CHECK(id==0x68 || id==0x70);
    if(reg==0x19) {
        const uint8_t expected[]={4,3,8,0,3};
        CHECK(n==(id==0x70?5u:4u));
        CHECK(std::equal(data,data+n,expected));
        std::copy_n(data,n,config);
    } else if(reg==0x6b) CHECK(n==2 && data[0]==1 && data[1]==0);
    else CHECK(reg==0x37 && n==2 && data[0]==0 && data[1]==1);
    ++writes;
    return HAL_OK;
}
int HAL_I2C_Mem_Read_IT(I2c* dev,unsigned addr,unsigned reg,unsigned width,uint8_t* data,unsigned n) {
    CHECK(!disabled && !pinsOwned && !held);
    CHECK(addr==(0x68<<1) && width==I2C_MEMADD_SIZE_8BIT);
    dev->ErrorCode=0;
    if(reg==0x75) {
        CHECK(n==1);
        ++identifications;
        if(scenario=="nack" || (scenario=="first_nack" && identifications==1)) dev->ErrorCode=4;
        data[0]=uint8_t(id);
    } else if(reg==0x19) {
        CHECK(n==(id==0x70?5u:4u));
        ++checks;
        std::copy_n(config,n,data);
        if(scenario=="mismatch" && DriverBoard::ms>=1600) data[4]^=1;
    } else {
        CHECK(reg==0x3a && n==15 && checks);
        ++samples;
        std::fill_n(data,n,0);
        data[0]=(scenario=="stale" && DriverBoard::ms>=1600)?0:1;
        if((scenario=="first_status" && samples==1) || scenario=="persistent_status" ||
           (scenario=="after_ready" && samples==150)) data[0]=0x11;
        data[5]=64; // 1 g along Z
        data[6]=uint8_t(samples);
        const int z=scenario=="slow_zero" ? (DriverBoard::ms<7550?1000:0) :
            scenario=="never_quiet" ? 1000 : (scenario=="first_clip" && samples==1)?32767:
            (DriverBoard::ms<1800 || scenario=="after_ready")?0:DriverBoard::ms<2000?-2948:2948;
        data[13]=uint8_t(uint16_t(z)>>8);
        data[14]=uint8_t(z);
    }
    return HAL_OK;
}

int main(int argc,char** argv) {
    using namespace DriverBoard;
    CHECK(argc==2);
    scenario=argv[1];
    GPIOB->IDR=GPIO_PIN_8|GPIO_PIN_9;
    const bool stuck=scenario=="sda_stuck" || scenario=="scl_stuck";
    fallingAck=scenario=="nrst_ack";
    const bool released=fallingAck || scenario=="nrst_first" || scenario=="nrst_ninth" || scenario=="nrst_no_busy";
    const bool busyOnly=scenario=="nrst_busy";
    if(released || stuck || busyOnly) {
        resetReason=1u<<26;
        if(!busyOnly) held=scenario=="scl_stuck"?GPIO_PIN_8:GPIO_PIN_9;
        if(scenario!="nrst_no_busy") regsI2c.SR2=I2C_SR2_BUSY;
        if(released && !fallingAck) releaseAt=scenario=="nrst_first"?1:9;
    }
    id=scenario=="mpu6050"?0x68:scenario=="unknown"?0x71:0x70;
    Controller c{};
    c.still=stationaryMs;
    const bool rejected=scenario=="unknown" || scenario=="nack";
    const bool noDisplay=scenario.rfind("oled_",0)==0;
    const bool transient=scenario.rfind("first_",0)==0;
    const bool normal=scenario=="mpu6050" || scenario=="mpu6500" || noDisplay || transient || released || busyOnly || scenario=="late_completion";
    if(scenario=="slow_zero" || scenario=="never_quiet") {
        const bool slow=scenario=="slow_zero";
        for(ms=0;ms<=12050;++ms) {
            pollImu(c);
            c.tick(ms);
            panel(c,0);
            CHECK(!c.unlocked);
            CHECK(bool(c.faults)==(!slow && ms>=12000));
            CHECK(indicators.beeping==Indicators::chime(ms));
            CHECK(indicators.grb==Indicators::breathe(ms));
        }
        CHECK(slow ? c.imu.ready(ms) : c.first==Imu);
        return 0;
    }
    for(ms=0;ms<8200;++ms) {
        if(scenario!="late_completion" || ms<1550 || ms>=1570) pollImu(c);
        if(released && !busStartup.ready) pollImu(c); // repeated foreground calls in one tick
        c.tick(ms);
        panel(c,0);
        if(transient && ms==1500)
            std::printf("1500 ms first=%lx at=%lu ready=%d\n",(unsigned long)c.first,
                        (unsigned long)c.snapshot.at,c.imu.ready(ms));
        if(scenario=="persistent_status") CHECK(bool(c.faults & Imu)==(ms>=3000));
        if(scenario=="after_ready" && samples==150 && c.imu.progress()==0) CHECK(c.faults & Imu);
        CHECK(indicators.beeping==Indicators::chime(ms));
        CHECK(bool(GPIOB->IDR & BEEP_Pin)==indicators.beeping);
        CHECK(indicators.grb==Indicators::breathe(ms));
        if(ms==1500) CHECK(c.imu.ready(ms)==(!stuck && !rejected &&
                                               scenario!="persistent_status"));
        if(normal && ms==1900) CHECK(c.imu.rate()>44 && c.imu.rate()<46);
        if(normal && ms==2300) CHECK(c.imu.rate()<-44 && c.imu.rate()>-46);
    }
    CHECK(!pinsOwned && !disabled && busStartup.ready==!stuck);
    CHECK(inits==unsigned(released || stuck || busyOnly));
    CHECK(edges==((released || scenario=="sda_stuck")?9u:0u) && stops==unsigned(released));
    CHECK(busStartup.clocks==edges && busStartup.busy==(busyOnly || stuck || (released && scenario!="nrst_no_busy")));
    CHECK(busStartup.scl==(scenario!="scl_stuck") && busStartup.sda==(!released && scenario!="sda_stuck"));
    if(stuck) CHECK(!identifications && !blocks && c.first==Imu && c.snapshot.at==3000);
    else if(rejected) CHECK(!writes && !samples && identifications>=2);
    else if(scenario!="persistent_status") CHECK(checks>10 && samples>100);
    CHECK(c.imu.ready(ms)==(normal || scenario=="after_ready"));
    if(transient) CHECK(c.first==0);
    if(scenario=="after_ready") CHECK(!c.faults && c.imu.ready(ms));
    CHECK((normal || scenario=="after_ready") ? !c.faults : (c.faults & Imu));
    if(!noDisplay && !stuck) CHECK(blocks>=64);
}

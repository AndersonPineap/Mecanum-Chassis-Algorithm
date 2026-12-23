#include "panel_internal.hpp"
#include <array>

namespace DriverBoard::panel_impl {
unsigned sensorFailures;

void retrySensor(Controller& c,uint32_t now,Job job) {
    c.imu.rejectReading();
    if(++sensorFailures>=3) {
        job=Job::Identify;
        sensorFailures=0;
    }
    bus.next=job;
    bus.sensorAt=now;
    bus.delay=job==Job::Identify?100:10;
}
// RM-MPU-6000A-00 regs 25-28, RM-MPU-6500A-00 regs 25-29.
// 200 Hz, gyro DLPF 3, +/-500 deg/s and +/-2 g. Only the 6500
// has ACCEL_CONFIG2 at 0x1d. Verify its filter on every readback.
constexpr std::array<uint8_t,5> settings{4,3,8,0,3};
unsigned configSize() { return bus.id==0x70 ? 5u : 4u; }
bool startSensor() {
    auto* d=bus.bytes.data();
    auto read=[d](uint8_t reg,uint16_t n) {
        return HAL_I2C_Mem_Read_IT(&hi2c1,mpu,reg,I2C_MEMADD_SIZE_8BIT,d,n)==HAL_OK;
    };
    auto write=[d](uint8_t reg,uint16_t n) {
        return HAL_I2C_Mem_Write_IT(&hi2c1,mpu,reg,I2C_MEMADD_SIZE_8BIT,d,n)==HAL_OK;
    };
    switch(bus.active) {
    case Job::Identify: return read(0x75,1);
    case Job::Wake: d[0]=1; d[1]=0; return write(0x6b,2);
    case Job::Setup:
        std::copy_n(settings.begin(),configSize(),d);
        return write(0x19,configSize());
    case Job::Enable: d[0]=0; d[1]=1; return write(0x37,2);
    case Job::Verify: return read(0x19,configSize());
    case Job::Sample: return read(0x3a,bus.bytes.size());
    default: return false;
    }
}
void complete(Controller& c,uint32_t now) {
    if(bus.active==Job::Idle) return;
    const bool busy=hi2c1.State!=HAL_I2C_STATE_READY;
    const bool stalled=busy && now-bus.started>=25;
    if(busy && !stalled) return;
    __DMB();
    const Job job=bus.active;
    bus.active=Job::Idle;
    const bool ok=!busy && !hi2c1.ErrorCode && !hi2c1.XferCount;
    if(stalled) {
        // Abort a stalled transaction. No DMA and no actuator calls in callbacks.
        HAL_NVIC_DisableIRQ(I2C1_EV_IRQn);
        HAL_NVIC_DisableIRQ(I2C1_ER_IRQn);
        if(HAL_I2C_Init(&hi2c1)!=HAL_OK) retrySensor(c,now);
        enableBusIrqs();
    }
    if(job==Job::Display) {
        // block is incremented at launch. Only completion of the last data
        // block confirms a full frame. The init packet also has block==0.
        if(!ok) bus.screenReady=false;
        else if(!bus.screenReady) bus.screenReady=true;
        return;
    }
    if(!ok) { retrySensor(c,now,job); return; }
    if(job!=Job::Sample) sensorFailures=0;
    bus.sensorAt=bus.started;
    bus.delay=0;
    switch(job) {
    case Job::Identify:
        if(bus.id && bus.id!=bus.bytes[0]) c.imu.invalidate();
        bus.id=bus.bytes[0];
        if(bus.id!=0x68 && bus.id!=0x70) retrySensor(c,now);
        else bus.next=Job::Wake;
        break;
    case Job::Wake: bus.next=Job::Setup; bus.delay=100; break;
    case Job::Setup: bus.next=Job::Enable; break;
    case Job::Enable: bus.next=Job::Verify; bus.fresh=now; break;
    case Job::Verify:
        if(!std::equal(settings.begin(),settings.begin()+configSize(),bus.bytes.begin())) {
            c.imu.invalidate();
            retrySensor(c,now);
            break;
        }
        bus.checked=now;
        bus.next=Job::Sample;
        bus.delay=5;
        break;
    case Job::Sample:
        // A timestamp from the start of the burst never adds queueing time to
        // its lifetime. A valid read alone cannot make a stale sample fresh.
        if(now-bus.started<ImuSensor::timeoutMs)
            c.imu.observe(bus.started,bus.bytes,!c.leased() && c.drive==Wheels{} && !stby(),c.gyroSign);
        if(c.imu.stamp()==bus.started) { bus.fresh=bus.started; sensorFailures=0; }
        if(now-bus.fresh>=ImuSensor::timeoutMs) retrySensor(c,now);
        else if(now-bus.checked>=100) bus.next=Job::Verify;
        else bus.delay=10;
        break;
    default: break;
    }
}
} // namespace DriverBoard::panel_impl

namespace DriverBoard {
void pollImu(Controller& c) {
    static bool initialized;
    if(!initialized) { panel_impl::enableBusIrqs(); initialized=true; }
    const uint32_t now=ms;
    if(!busStartup.ready) panel_impl::prepareBus(now);
    panel_impl::complete(c,now);
    if(now-panel_impl::bus.sensorAt<panel_impl::bus.delay || !panel_impl::freeBus()) return;
    panel_impl::bus.started=now;
    panel_impl::bus.active=panel_impl::bus.next;
    if(!panel_impl::startSensor()) {
        panel_impl::bus.active=panel_impl::Job::Idle;
        panel_impl::retrySensor(c,now,panel_impl::bus.next);
    }
}
} // namespace DriverBoard

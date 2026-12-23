#pragma once
#include "hardware.hpp"
#include "indicators.hpp"
#include "i2c.h"
#ifdef DRIVERBOARD_ENCODER_AB
#include "encoder_diag.hpp"
#elif defined(DRIVERBOARD_MONITOR_LB)
#include "lb_monitor.hpp"
#endif
#include <algorithm>
#include <cstdio>

namespace DriverBoard::panel_impl {
constexpr unsigned oled=0x3c<<1, mpu=0x68<<1;

// A single foreground bus owner. Only the HAL transport runs in the IRQ.
// Never reuse a transfer buffer until completion or peripheral reset.
enum class Job { Idle, Identify, Wake, Setup, Enable, Verify, Sample, Display };
struct BusState {
    Job active=Job::Idle, next=Job::Identify;
    uint8_t id=0; // WHO_AM_I, independent of the shared 0x68 device address.
    uint32_t started=0, sensorAt=0, delay=100, checked=0, fresh=0, screenAt=0;
    bool screenReady=false;
    unsigned block=0;
    ImuSensor::Burst bytes{};
};
extern BusState bus;
extern uint8_t pixels[8][128];
extern unsigned sensorFailures;

void enableBusIrqs();
void prepareBus(uint32_t now);
bool freeBus();
void retrySensor(Controller& c,uint32_t now,Job job=Job::Identify);
bool startSensor();
void complete(Controller& c,uint32_t now);
void row(int y,const char* text);
void compose(const Controller& c,unsigned page);
void screen(const Controller& c,unsigned page,uint32_t now);
} // namespace DriverBoard::panel_impl

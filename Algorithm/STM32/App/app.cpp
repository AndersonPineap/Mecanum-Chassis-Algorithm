#include "app_internal.hpp"
#include "watch.hpp"
#include <vehicle.hpp>
#ifdef DRIVERBOARD_ENCODER_AB
#include "encoder_diag.hpp"
#elif defined(DRIVERBOARD_MONITOR_LB)
#include "lb_monitor.hpp"
#endif

namespace DriverBoard {
extern "C" void DriverBoard_Init() {
    startProtection();
    __HAL_RCC_RNG_CLK_ENABLE();
    RNG->CR=RNG_CR_RNGEN;
    chassis.mode=static_cast<Mode>(DRIVERBOARD_MODE);
    chassis.tuning=vehicleTuning();
#if defined(DRIVERBOARD_LOOP) || defined(DRIVERBOARD_ULTIMATE)
    // 2026-12-22 hand-turn recheck. Positive is wheel top toward chassis front.
    chassis.tuning.motorSign={1,-1,1,-1};
    chassis.tuning.encoderSign={-1,1,1,1};
    chassis.tuning.counts={1773,1759,lb::risesPerTurn,1768};
    chassis.tuning.maxCountsPerMs={20,20,5,20};
#endif
#ifdef DRIVERBOARD_ULTIMATE
    chassis.tuning.singlePhaseLB=true;
#endif
#ifdef DRIVERBOARD_MONITOR_LB
    chassis.tuning.counts[lb::index]=lb::risesPerTurn;
    chassis.tuning.maxCountsPerMs[lb::index]=5;
    chassis.tuning.encoderSign[lb::index]=1;
    lb::meter.clear(chassis);
#endif
    chassis.limits=vehicleServoLimits;
    chassis.gyroSign=vehicleGyroSign;
    chassis.outputsApproved=vehicleApproved && !debugging() && chassis.mode!=Mode::Monitor;
#ifdef DRIVERBOARD_PULSE
    chassis.outputsApproved=false; // never grant remote or servo permission
#endif
    if(!chassis.tuning.sensorsValid() || (chassis.gyroSign!=1 && chassis.gyroSign!=-1))
        chassis.trip(Init,ms);
    if(!clockReady() || HAL_RCC_GetSysClockFreq()!=168000000 || HAL_RCC_GetPCLK1Freq()!=42000000 ||
       HAL_RCC_GetPCLK2Freq()!=84000000) chassis.trip(Clock,ms);
    if((resetReason & (RCC_CSR_SFTRSTF|RCC_CSR_LPWRRSTF|RCC_CSR_IWDGRSTF|RCC_CSR_WWDGRSTF)) ||
       ((resetReason & RCC_CSR_BORRSTF) && !(resetReason & RCC_CSR_PORRSTF)))
        chassis.trip(Reset,ms);
    startEncoders();
    sampled=ms;
#ifdef DRIVERBOARD_ENCODER_AB
    ab::start();
#endif
    startSerial(chassis);
}
extern "C" void DriverBoard_Poll() {
    {
        Guard lock;
        reconcile(chassis);
    }
    pollImu(chassis);
    chassis.tick(ms);
    measure();
    button();
    refill();
    if(debugging() && chassis.outputsApproved) chassis.trip(Init,ms);
    // Cut unhealthy outputs before servicing new commands. Commit also rechecks deadlines.
    if(chassis.faults || chassis.outputPaused) commit(chassis);
    receive(chassis);
    commit(chassis);
    panel(chassis,page);
    report(chassis);
    progress(sampled);
}
} // namespace DriverBoard

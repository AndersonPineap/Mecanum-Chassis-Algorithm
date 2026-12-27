#include "app_internal.hpp"
#include "watch.hpp"
#include "lb_monitor.hpp"
#include <vehicle.hpp>

namespace DriverBoard {
extern "C" void DriverBoard_Init() {
    startProtection();
    __HAL_RCC_RNG_CLK_ENABLE();
    RNG->CR=RNG_CR_RNGEN;
    chassis.tuning=vehicleTuning();
    chassis.limits=vehicleServoLimits;
    chassis.gyroSign=vehicleGyroSign;
    chassis.outputsApproved=vehicleApproved && !debugging();
    lb::meter.clear(chassis);
    if(!chassis.tuning.sensorsValid() || (chassis.gyroSign!=1 && chassis.gyroSign!=-1))
        chassis.trip(Init,ms);
    if(!clockReady() || HAL_RCC_GetSysClockFreq()!=168000000 || HAL_RCC_GetPCLK1Freq()!=42000000 ||
       HAL_RCC_GetPCLK2Freq()!=84000000) chassis.trip(Clock,ms);
    if((resetReason & (RCC_CSR_SFTRSTF|RCC_CSR_LPWRRSTF|RCC_CSR_IWDGRSTF|RCC_CSR_WWDGRSTF)) ||
       ((resetReason & RCC_CSR_BORRSTF) && !(resetReason & RCC_CSR_PORRSTF)))
        chassis.trip(Reset,ms);
    startEncoders();
    sampled=ms;
    startSerial(chassis); 
}
extern "C" void DriverBoard_Poll() {
    {
        Guard lock;
        reconcile(chassis);
    }
    pollImu(chassis); //轮询IMU
    chassis.tick(ms);
    measure(); //读取轮子编码器增量并计算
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

#include "panel_internal.hpp"

extern "C" void I2C1_EV_IRQHandler() { HAL_I2C_EV_IRQHandler(&hi2c1); }
extern "C" void I2C1_ER_IRQHandler() {
    HAL_I2C_ER_IRQHandler(&hi2c1);
    if(hi2c1.ErrorCode) __HAL_I2C_DISABLE_IT(&hi2c1,I2C_IT_EVT|I2C_IT_BUF|I2C_IT_ERR);
}

namespace DriverBoard::panel_impl {
BusState bus;

void enableBusIrqs() {
    for(auto irq:{I2C1_EV_IRQn,I2C1_ER_IRQn}) {
        HAL_NVIC_SetPriority(irq,5,0);
        HAL_NVIC_ClearPendingIRQ(irq);
        HAL_NVIC_EnableIRQ(irq);
    }
}
// NRST may interrupt a byte while the OLED and IMU remain powered.
// Only take over the pins before the very first transaction on this bus.
constexpr uint16_t scl=GPIO_PIN_8,sda=GPIO_PIN_9;
namespace {
bool high(uint16_t pin) { return HAL_GPIO_ReadPin(GPIOB,pin)==GPIO_PIN_SET; }
void busPins(uint32_t mode) {
    GPIO_InitTypeDef pins{};
    pins.Pin=scl|sda;
    pins.Mode=mode;
    pins.Pull=GPIO_NOPULL;
    pins.Speed=GPIO_SPEED_FREQ_VERY_HIGH;
    pins.Alternate=GPIO_AF4_I2C1;
    HAL_GPIO_Init(GPIOB,&pins);
}
}
void prepareBus(uint32_t now) {
    enum class Step { Inspect, Low, Release, Check, StopData, StopClock, StopEnd, Restore, Wait };
    static Step step=Step::Inspect;
    static uint32_t last=0;
    auto& b=busStartup;
    if(b.ready || now==last) return;
    last=now;
    // One edge per tick, no busy wait and no masking of protection IRQs.
    switch(step) {
    case Step::Inspect:
        if(now<100) return;
        b.scl=high(scl);
        b.sda=high(sda);
        b.busy=(hi2c1.Instance->SR2 & I2C_SR2_BUSY)!=0;
        if(b.scl && b.sda && !b.busy) { b.ready=true; return; }
        HAL_NVIC_DisableIRQ(I2C1_EV_IRQn);
        HAL_NVIC_DisableIRQ(I2C1_ER_IRQn);
        __HAL_I2C_DISABLE(&hi2c1);
        HAL_GPIO_WritePin(GPIOB,scl|sda,GPIO_PIN_SET);
        busPins(GPIO_MODE_OUTPUT_OD);
        step=Step::Low;
        break;
    case Step::Low:
        if(!high(scl) || high(sda)) { step=Step::Restore; break; }
        HAL_GPIO_WritePin(GPIOB,scl,GPIO_PIN_RESET);
        step=Step::Release;
        break;
    case Step::Release:
        HAL_GPIO_WritePin(GPIOB,scl,GPIO_PIN_SET);
        step=Step::Check;
        break;
    case Step::Check:
        if(!high(scl)) { step=Step::Restore; break; }
        // UM10204 bus clear. Leave SDA released for a full byte and NACK.
        // Complete the falling edge too. A slave can hold ACK until then.
        ++b.clocks;
        HAL_GPIO_WritePin(GPIOB,scl,GPIO_PIN_RESET);
        step=b.clocks==9 ? Step::StopData : Step::Release;
        break;
    case Step::StopData:
        if(!high(sda)) {
            HAL_GPIO_WritePin(GPIOB,scl,GPIO_PIN_SET);
            step=Step::Restore;
            break;
        }
        HAL_GPIO_WritePin(GPIOB,sda,GPIO_PIN_RESET);
        step=Step::StopClock;
        break;
    case Step::StopClock:
        HAL_GPIO_WritePin(GPIOB,scl,GPIO_PIN_SET);
        step=Step::StopEnd;
        break;
    case Step::StopEnd:
        HAL_GPIO_WritePin(GPIOB,sda,GPIO_PIN_SET);
        step=Step::Restore;
        break;
    case Step::Restore:
        busPins(GPIO_MODE_AF_OD);
        // HAL performs SWRST and reinstalls the original I2C1 timings.
        if(HAL_I2C_Init(&hi2c1)==HAL_OK) enableBusIrqs();
        step=Step::Wait;
        break;
    case Step::Wait:
        b.ready=high(scl) && high(sda) && hi2c1.State==HAL_I2C_STATE_READY &&
                !(hi2c1.Instance->SR2 & I2C_SR2_BUSY);
        break;
    }
}
bool freeBus() {
    // In particular avoid HAL's internal BUSY wait before an IT transfer.
    return busStartup.ready && bus.active==Job::Idle && hi2c1.State==HAL_I2C_STATE_READY &&
           !(hi2c1.Instance->SR2 & I2C_SR2_BUSY);
}
} // namespace DriverBoard::panel_impl

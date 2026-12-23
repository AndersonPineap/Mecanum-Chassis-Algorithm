#pragma once
#include "main.h"
// Host-only transport for the real foreground I2C scheduler in panel.cpp.
constexpr int I2C1_EV_IRQn=31,I2C1_ER_IRQn=32,HAL_I2C_STATE_READY=0;
constexpr unsigned I2C_SR2_BUSY=2,I2C_MEMADD_SIZE_8BIT=1,RGB_Pin=1<<6,BEEP_Pin=1<<12;
inline TestPins b;
inline auto* GPIOB=&b;
struct I2cRegs { unsigned SR2=0; };
inline I2cRegs regsI2c;
struct I2c {
    I2cRegs* Instance=&regsI2c;
    unsigned State=0,ErrorCode=0,XferCount=0;
};
inline I2c hi2c1;
constexpr unsigned __NVIC_PRIO_BITS=4;
inline unsigned basePri;
inline unsigned __get_BASEPRI(){return basePri;}
inline void __set_BASEPRI_MAX(unsigned v){basePri=v;}
inline void __set_BASEPRI(unsigned v){basePri=v;}
inline void __ISB(){}
inline void HAL_NVIC_ClearPendingIRQ(int){}
inline void HAL_NVIC_DisableIRQ(int){}
inline void HAL_I2C_EV_IRQHandler(I2c*){}
inline void HAL_I2C_ER_IRQHandler(I2c*){}
#define __HAL_I2C_DISABLE_IT(handle, flags) ((void)0)
constexpr unsigned GPIO_PIN_8=1<<8,GPIO_PIN_9=1<<9,GPIO_MODE_OUTPUT_OD=1,GPIO_MODE_AF_OD=2;
constexpr unsigned GPIO_NOPULL=0,GPIO_SPEED_FREQ_VERY_HIGH=3,GPIO_AF4_I2C1=4;
constexpr int GPIO_PIN_SET=1,GPIO_PIN_RESET=0;
struct GPIO_InitTypeDef { unsigned Pin,Mode,Pull,Speed,Alternate; };
inline bool pinsOwned=false,disabled=false;
inline unsigned held=0,edges=0,stops=0,inits=0,releaseAt=0;
inline bool fallingAck=false,clockHigh=false;
inline void __HAL_I2C_DISABLE(I2c*) { disabled=true; }
inline void HAL_GPIO_Init(TestPins* port,GPIO_InitTypeDef* cfg) {
    CHECK(port==GPIOB && cfg->Pin==(GPIO_PIN_8|GPIO_PIN_9) && disabled);
    CHECK(cfg->Pull==GPIO_NOPULL && cfg->Alternate==GPIO_AF4_I2C1);
    CHECK(cfg->Mode==(pinsOwned?GPIO_MODE_AF_OD:GPIO_MODE_OUTPUT_OD));
    pinsOwned=!pinsOwned;
}
inline int HAL_GPIO_ReadPin(TestPins* port,unsigned pin) { return (port->IDR & ~held & pin)!=0; }
inline void HAL_GPIO_WritePin(TestPins* port,unsigned pin,int state) {
    CHECK(port==GPIOB && disabled && !(pin & ~(GPIO_PIN_8|GPIO_PIN_9)));
    if(pinsOwned && pin==GPIO_PIN_8 && (port->IDR & GPIO_PIN_9)) {
        if(state && edges+1==releaseAt) held=0;
        if(!state && clockHigh && ++edges==9 && fallingAck) held=0;
        clockHigh=state;
    }
    if(pinsOwned && state && pin==GPIO_PIN_9 && HAL_GPIO_ReadPin(port,GPIO_PIN_8)) ++stops;
    port->BSRR=state?pin:pin<<16;
}
inline int HAL_I2C_Init(I2c* dev){
    ++inits;
    CHECK(!pinsOwned);
    disabled=false;
    dev->Instance->SR2=held?I2C_SR2_BUSY:0;
    return HAL_OK;
}
int HAL_I2C_Master_Transmit_IT(I2c*,unsigned,uint8_t*,unsigned);
int HAL_I2C_Mem_Read_IT(I2c*,unsigned,unsigned,unsigned,uint8_t*,unsigned);
int HAL_I2C_Mem_Write_IT(I2c*,unsigned,unsigned,unsigned,uint8_t*,unsigned);

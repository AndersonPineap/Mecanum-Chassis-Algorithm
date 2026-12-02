#pragma once

#include <array>
#include <cstdint>

enum HAL_StatusTypeDef { HAL_OK, HAL_ERROR, HAL_BUSY };
enum GPIO_PinState { GPIO_PIN_RESET, GPIO_PIN_SET };

struct GPIO_TypeDef { uint16_t pins = 0; };
struct TIM_HandleTypeDef {
    uint32_t period = 0;
    uint32_t counter = 0;
    std::array<uint32_t, 4> compare{};
};

extern TIM_HandleTypeDef htim1, htim2, htim3, htim4, htim5, htim8;
extern GPIO_TypeDef directionPort, standbyPort;
inline GPIO_TypeDef* const GPIOD = &directionPort;
inline GPIO_TypeDef* const STBY_GPIO_Port = &standbyPort;

constexpr uint16_t LF1_Pin = 1 << 0, LF2_Pin = 1 << 1;
constexpr uint16_t RF1_Pin = 1 << 2, RF2_Pin = 1 << 3;
constexpr uint16_t LB1_Pin = 1 << 4, LB2_Pin = 1 << 5;
constexpr uint16_t RB1_Pin = 1 << 6, RB2_Pin = 1 << 7;
constexpr uint16_t STBY_Pin = 1 << 8;
constexpr uint32_t TIM_CHANNEL_1 = 0, TIM_CHANNEL_2 = 4, TIM_CHANNEL_3 = 8, TIM_CHANNEL_4 = 12;
constexpr uint32_t TIM_CHANNEL_ALL = 0x3c;

HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef* timer, uint32_t channel);
HAL_StatusTypeDef HAL_TIM_Encoder_Start(TIM_HandleTypeDef* timer, uint32_t channel);
void HAL_GPIO_WritePin(GPIO_TypeDef* port, uint16_t pin, GPIO_PinState value);
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef* port, uint16_t pin);
uint32_t HAL_GetTick();

inline uint32_t __HAL_TIM_GET_AUTORELOAD(TIM_HandleTypeDef* timer) { return timer->period; }
inline uint32_t __HAL_TIM_GET_COUNTER(TIM_HandleTypeDef* timer) { return timer->counter; }
inline uint32_t __HAL_TIM_GET_COMPARE(TIM_HandleTypeDef* timer, uint32_t channel)
{
    return timer->compare[channel / 4];
}
inline void __HAL_TIM_SET_COMPARE(TIM_HandleTypeDef* timer, uint32_t channel, uint32_t value)
{
    timer->compare[channel / 4] = value;
}

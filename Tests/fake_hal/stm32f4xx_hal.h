#pragma once

#include "tim.h"

struct RCC_TypeDef {
    uint32_t CR = 0;
};
extern RCC_TypeDef fakeRcc;
extern uint32_t fakeSysclk;
inline RCC_TypeDef* const RCC = &fakeRcc;

constexpr uint32_t RCC_CR_HSEON = 1 << 16, RCC_CR_HSERDY = 1 << 17, RCC_CR_PLLON = 1 << 24;
constexpr uint32_t RCC_SYSCLKSOURCE_STATUS_HSI = 0, RCC_SYSCLKSOURCE_STATUS_PLLCLK = 8;
constexpr uint32_t RCC_OSCILLATORTYPE_HSE = 1, RCC_OSCILLATORTYPE_HSI = 2;
constexpr uint32_t RCC_HSE_OFF = 0, RCC_HSI_ON = 1, RCC_HSICALIBRATION_DEFAULT = 0x10;
constexpr uint32_t RCC_PLL_ON = 2, RCC_PLLSOURCE_HSI = 0, RCC_PLLP_DIV2 = 2;

struct RCC_OscInitTypeDef {
    uint32_t OscillatorType, HSEState, HSIState, HSICalibrationValue;
    struct {
        uint32_t PLLState, PLLSource, PLLM, PLLN, PLLP, PLLQ;
    } PLL;
};

inline uint32_t __HAL_RCC_GET_SYSCLK_SOURCE() { return fakeSysclk; }
HAL_StatusTypeDef HAL_RCC_OscConfig(RCC_OscInitTypeDef* config);

#include "startup_clock.h"
#include "stm32f4xx_hal.h"

namespace {

bool startupClockInProgress = false;

} // namespace

void StartupClock_Begin(void)
{
    startupClockInProgress = true;
}

void StartupClock_End(void)
{
    startupClockInProgress = false;
}

bool StartupClock_TryHsiFallback(void)
{
    // The generated HSE configuration has not reached the PLL if HSE did not start.
    // In all other cases Error_Handler must retain its normal fatal behavior.
    constexpr auto clockFlags = RCC_CR_HSEON | RCC_CR_HSERDY | RCC_CR_PLLON;
    if (!startupClockInProgress || __HAL_RCC_GET_SYSCLK_SOURCE() != RCC_SYSCLKSOURCE_STATUS_HSI
        || (RCC->CR & clockFlags) != RCC_CR_HSEON) {
        return false;
    }
    startupClockInProgress = false;

    RCC_OscInitTypeDef clock{};
    clock.OscillatorType = RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_HSI;
    clock.HSEState = RCC_HSE_OFF;
    clock.HSIState = RCC_HSI_ON;
    clock.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    // Keep the generated system, bus and peripheral clock rates: 16 MHz / 16 × 336 / 2.
    clock.PLL.PLLState = RCC_PLL_ON;
    clock.PLL.PLLSource = RCC_PLLSOURCE_HSI;
    clock.PLL.PLLM = 16;
    clock.PLL.PLLN = 336;
    clock.PLL.PLLP = RCC_PLLP_DIV2;
    clock.PLL.PLLQ = 7;
    return HAL_RCC_OscConfig(&clock) == HAL_OK;
}

#include "check.hpp"
#include "startup_clock.h"
#include "stm32f4xx_hal.h"

RCC_TypeDef fakeRcc;
uint32_t fakeSysclk = RCC_SYSCLKSOURCE_STATUS_HSI;

namespace {

unsigned attempts = 0;
HAL_StatusTypeDef result = HAL_OK;
constexpr uint32_t observedHseTimeout = 0x00016B83;

} // namespace

HAL_StatusTypeDef HAL_RCC_OscConfig(RCC_OscInitTypeDef* config)
{
    ++attempts;
    CHECK(config->OscillatorType == (RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_HSI));
    CHECK(config->HSEState == RCC_HSE_OFF && config->HSIState == RCC_HSI_ON);
    CHECK(config->HSICalibrationValue == RCC_HSICALIBRATION_DEFAULT);
    CHECK(config->PLL.PLLState == RCC_PLL_ON && config->PLL.PLLSource == RCC_PLLSOURCE_HSI);
    const auto vco = 16000000 / config->PLL.PLLM * config->PLL.PLLN;
    CHECK(vco / config->PLL.PLLP == 168000000 && vco / config->PLL.PLLQ == 48000000);
    return result;
}

int main()
{
    fakeRcc.CR = observedHseTimeout;
    CHECK(!StartupClock_TryHsiFallback() && attempts == 0);
    StartupClock_Begin();
    CHECK(StartupClock_TryHsiFallback() && attempts == 1);
    CHECK(!StartupClock_TryHsiFallback() && attempts == 1);

    StartupClock_Begin();
    fakeRcc.CR = observedHseTimeout | RCC_CR_HSERDY;
    CHECK(!StartupClock_TryHsiFallback() && attempts == 1);
    fakeRcc.CR = observedHseTimeout | RCC_CR_PLLON;
    CHECK(!StartupClock_TryHsiFallback() && attempts == 1);
    fakeRcc.CR = observedHseTimeout;
    fakeSysclk = RCC_SYSCLKSOURCE_STATUS_PLLCLK;
    CHECK(!StartupClock_TryHsiFallback() && attempts == 1);
    StartupClock_End();
    fakeSysclk = RCC_SYSCLKSOURCE_STATUS_HSI;
    CHECK(!StartupClock_TryHsiFallback() && attempts == 1);

    StartupClock_Begin();
    result = HAL_ERROR;
    CHECK(!StartupClock_TryHsiFallback() && attempts == 2);
    CHECK(!StartupClock_TryHsiFallback() && attempts == 2);
}

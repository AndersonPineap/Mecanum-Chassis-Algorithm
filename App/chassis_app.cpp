#include "chassis_app.h"
#include "chassis_protocol.hpp"
#include "tim.h"
#include "usart.h"

#include <atomic>
#include <cinttypes>
#include <cstdio>

namespace {

struct Wheel {
    uint32_t channel;
    uint16_t in1;
    uint16_t in2;
};

constexpr std::array<Wheel, 4> wheels{{
    {TIM_CHANNEL_1, LF1_Pin, LF2_Pin}, {TIM_CHANNEL_2, RF1_Pin, RF2_Pin},
    {TIM_CHANNEL_3, LB1_Pin, LB2_Pin}, {TIM_CHANNEL_4, RB1_Pin, RB2_Pin},
}};
std::array<int, 4> wheelDuty{};
bool pwmReady = false;
uint32_t lastJog = 0;
uint32_t lastReport = 0;

std::array<uint8_t, 128> rxRing{};
std::atomic<unsigned> rxHead{0};
std::atomic<unsigned> rxTail{0};
std::atomic<bool> rxLost{false};
uint8_t rxByte = 0;
chassis::LineBuffer uartLines;

std::array<int, 4> jogDuty(chassis::Jog jog)
{
    const int d = jog.duty;
    switch (jog.direction) {
    case 'F': return {d, d, d, d};
    case 'B': return {-d, -d, -d, -d};
    case 'L': return {-d, d, d, -d};
    case 'R': return {d, -d, -d, d};
    case 'Q': return {-d, d, -d, d};
    case 'E': return {d, -d, d, -d};
    case '1': return {d, 0, 0, 0};
    case '2': return {0, d, 0, 0};
    case '3': return {0, 0, d, 0};
    case '4': return {0, 0, 0, d};
    default: return {};
    }
}

void setWheelDuty(const std::array<int, 4>& duty)
{
    if (duty == wheelDuty) {
        return;
    }
    HAL_GPIO_WritePin(STBY_GPIO_Port, STBY_Pin, GPIO_PIN_RESET);
    const uint32_t period = __HAL_TIM_GET_AUTORELOAD(&htim1) + 1;
    bool moving = false;
    for (std::size_t i = 0; i < wheels.size(); ++i) {
        const auto& wheel = wheels[i];
        HAL_GPIO_WritePin(GPIOD, wheel.in1, duty[i] > 0 ? GPIO_PIN_SET : GPIO_PIN_RESET);
        HAL_GPIO_WritePin(GPIOD, wheel.in2, duty[i] < 0 ? GPIO_PIN_SET : GPIO_PIN_RESET);
        const int magnitude = duty[i] < 0 ? -duty[i] : duty[i];
        __HAL_TIM_SET_COMPARE(&htim1, wheel.channel, period * magnitude / 100);
        moving |= magnitude != 0;
    }
    wheelDuty = duty;
    if (moving) {
        HAL_GPIO_WritePin(STBY_GPIO_Port, STBY_Pin, GPIO_PIN_SET);
    }
}

void sendFrame(char* data, int size, std::size_t capacity)
{
    if (size > 0 && static_cast<std::size_t>(size) < capacity) {
        HAL_UART_Transmit(&huart2, reinterpret_cast<uint8_t*>(data),
                          static_cast<uint16_t>(size), 10);
    }
}

void receiveFrame(std::string_view line)
{
    chassis::Jog jog;
    if (chassis::parseJog(line, jog)) {
        if (pwmReady) {
            setWheelDuty(jogDuty(jog));
            lastJog = HAL_GetTick();
        }
        return;
    }

    uint32_t id = 0;
    if (line.substr(0, 5) == "PING," && chassis::parseInteger(line.substr(5), id)) {
        char reply[24];
        const int size = std::snprintf(reply, sizeof(reply), "PONG,%" PRIu32 ",STM\n", id);
        sendFrame(reply, size, sizeof(reply));
    }
}

void report()
{
    int measured[4];
    const uint32_t period = __HAL_TIM_GET_AUTORELOAD(&htim1) + 1;
    for (std::size_t i = 0; i < wheels.size(); ++i) {
        const int duty = __HAL_TIM_GET_COMPARE(&htim1, wheels[i].channel) * 100 / period;
        measured[i] = wheelDuty[i] < 0 ? -duty : duty;
    }
    char frame[64];
    const int size = std::snprintf(frame, sizeof(frame), "S,%d,%d,%d,%d,%d,%u,%u,%u\n",
        HAL_GPIO_ReadPin(STBY_GPIO_Port, STBY_Pin) == GPIO_PIN_SET,
        measured[0], measured[1], measured[2], measured[3],
        static_cast<unsigned>(__HAL_TIM_GET_COMPARE(&htim8, TIM_CHANNEL_1)),
        static_cast<unsigned>(__HAL_TIM_GET_COMPARE(&htim8, TIM_CHANNEL_2)),
        static_cast<unsigned>(__HAL_TIM_GET_COMPARE(&htim8, TIM_CHANNEL_3)));
    sendFrame(frame, size, sizeof(frame));
}

void startRx()
{
    if (HAL_UART_Receive_IT(&huart2, &rxByte, 1) == HAL_ERROR) {
        rxLost = true;
    }
}

} // namespace

void ChassisApp_Init(void)
{
    pwmReady = true;
    for (const auto& wheel : wheels) {
        pwmReady &= HAL_TIM_PWM_Start(&htim1, wheel.channel) == HAL_OK;
    }
    startRx();
}

void ChassisApp_Run(void)
{
    if (rxLost.exchange(false)) {
        setWheelDuty({});
        rxTail = rxHead.load();
        uartLines.discardLine();
        startRx();
    }
    for (unsigned count = 0; count < rxRing.size() && rxTail != rxHead; ++count) {
        const unsigned tail = rxTail;
        const unsigned char byte = rxRing[tail];
        rxTail = (tail + 1) % rxRing.size();
        uartLines.feed(&byte, 1, receiveFrame);
    }
    const uint32_t now = HAL_GetTick();
    if (now - lastJog >= chassis::jogTimeoutMs) {
        setWheelDuty({});
    }
    if (now - lastReport >= 200) {
        lastReport = now;
        report();
    }
}

extern "C" void HAL_UART_RxCpltCallback(UART_HandleTypeDef* uart)
{
    if (uart != &huart2) {
        return;
    }
    const unsigned head = rxHead;
    const unsigned next = (head + 1) % rxRing.size();
    if (next == rxTail) {
        rxLost = true;
    } else {
        rxRing[head] = rxByte;
        rxHead = next;
    }
    startRx();
}

extern "C" void HAL_UART_ErrorCallback(UART_HandleTypeDef* uart)
{
    if (uart == &huart2) {
        rxLost = true;
        startRx();
    }
}

#include "chassis_app.h"
#include "chassis_control.hpp"
#include "chassis_protocol.hpp"
#include "connection_screen.hpp"
#include "oled_debug_protocol.hpp"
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
    TIM_HandleTypeDef* encoder;
    chassis::CounterWidth counterWidth;
    int motorSign;
    int encoderSign;
    uint32_t countsPerWheelTurn;
};

using chassis::CounterWidth;
// Calibrate motor direction, encoder direction and quadrature counts per wheel turn.
constexpr chassis::Wheels<Wheel> wheels{{
    {TIM_CHANNEL_1, LF1_Pin, LF2_Pin, &htim2, CounterWidth::bits32, 1, 1, 0},
    {TIM_CHANNEL_2, RF1_Pin, RF2_Pin, &htim3, CounterWidth::bits16, 1, 1, 0},
    {TIM_CHANNEL_3, LB1_Pin, LB2_Pin, &htim4, CounterWidth::bits16, 1, 1, 0},
    {TIM_CHANNEL_4, RB1_Pin, RB2_Pin, &htim5, CounterWidth::bits32, 1, 1, 0},
}};
constexpr bool reportRpm = wheels[0].countsPerWheelTurn && wheels[1].countsPerWheelTurn
    && wheels[2].countsPerWheelTurn && wheels[3].countsPerWheelTurn;
constexpr uint32_t encoderPeriodMs = 20;
constexpr uint32_t reportPeriodMs = 200;
constexpr uint32_t hc05ActivityMs = 2000;
constexpr uint32_t hc05PreviewGapMs = 40;
constexpr uint32_t oledDataHoldMs = 4000;
constexpr uint32_t oledStopHoldMs = 700;

struct EncoderState {
    bool ready = false;
    uint32_t previous = 0;
    std::optional<chassis::EncoderReading> sample;
};

enum class WirelessSource : uint8_t { esp, hc05, none };

struct WirelessReceiver {
    UART_HandleTypeDef* uart;
    uint8_t byte = 0;
    chassis::LineBuffer lines{};
};

struct RxByte {
    uint8_t value;
    WirelessSource source;
    uint32_t receivedMs;
};

chassis::Wheels<EncoderState> encoders{};
chassis::Wheels<int> wheelDuty{};
chassis::ManualJog manualJog;
WirelessSource motionSource = WirelessSource::none;
bool pwmReady = false;
uint32_t lastEncoderSample = 0;
uint32_t lastReport = 0;
chassis::WirelessStatus espRadio{};
uint32_t lastEspReport = 0;
bool espSeen = false;
std::atomic<bool> hc05Received{false};
uint32_t lastHc05Activity = 0;
bool hc05Active = false;
chassis::OledDebugData hc05Preview{};
uint32_t hc05PreviewAt = 0;
chassis::OledDebugData oledData{};
chassis::OledDebugSource oledSource = chassis::OledDebugSource::hc05;
uint32_t oledDataAt = 0;
char oledDirection = 0;
uint32_t oledStopAt = 0;

std::array<RxByte, 128> rxRing{};
std::atomic<unsigned> rxHead{0};
std::atomic<unsigned> rxTail{0};
std::atomic<unsigned> rxLost{0};
std::array<WirelessReceiver, 2> receivers{{{&huart2}, {&huart4}}};

std::array<uint32_t, 8> pendingPongs{};
std::size_t pongHead = 0;
std::size_t pongCount = 0;
std::atomic<bool> txBusy{false};
char txFrame[128];

void setWheelDuty(const chassis::Wheels<int>& duty)
{
    if (duty == wheelDuty) {
        return;
    }
    HAL_GPIO_WritePin(STBY_GPIO_Port, STBY_Pin, GPIO_PIN_RESET);
    const uint32_t period = __HAL_TIM_GET_AUTORELOAD(&htim1) + 1;
    bool moving = false;
    for (std::size_t i = 0; i < wheels.size(); ++i) {
        const auto& wheel = wheels[i];
        const int output = duty[i] * wheel.motorSign;
        HAL_GPIO_WritePin(GPIOD, wheel.in1, output > 0 ? GPIO_PIN_SET : GPIO_PIN_RESET);
        HAL_GPIO_WritePin(GPIOD, wheel.in2, output < 0 ? GPIO_PIN_SET : GPIO_PIN_RESET);
        const int magnitude = output < 0 ? -output : output;
        __HAL_TIM_SET_COMPARE(&htim1, wheel.channel, period * magnitude / 100);
        moving |= magnitude != 0;
    }
    wheelDuty = duty;
    if (moving) {
        HAL_GPIO_WritePin(STBY_GPIO_Port, STBY_Pin, GPIO_PIN_SET);
    }
}

void stopMotion()
{
    manualJog.stop();
    motionSource = WirelessSource::none;
    setWheelDuty({});
}

void updateMotion(uint32_t now)
{
    manualJog.expire(now);
    if (manualJog.duty() == chassis::Wheels<int>{}) {
        motionSource = WirelessSource::none;
    }
    if (pwmReady) {
        setWheelDuty(manualJog.duty());
    }
}

bool startTx(int size)
{
    if (size <= 0 || static_cast<std::size_t>(size) >= sizeof(txFrame)) {
        return false;
    }
    txBusy = true;
    if (HAL_UART_Transmit_IT(&huart2, reinterpret_cast<uint8_t*>(txFrame),
                             static_cast<uint16_t>(size)) == HAL_OK) {
        return true;
    }
    txBusy = false;
    return false;
}

void publishOledData(const chassis::OledDebugData& data, chassis::OledDebugSource source, uint32_t at)
{
    if (data.size != 0 && (oledData.size == 0 || at - oledDataAt < 0x80000000u)) {
        oledData = data;
        oledSource = source;
        oledDataAt = at;
    }
}

void finishHc05Preview(bool jogFrame)
{
    if (!jogFrame) {
        if (!hc05Preview.truncated && hc05Preview.size && hc05Preview.bytes[hc05Preview.size - 1] == '\r') {
            --hc05Preview.size;
        }
        publishOledData(hc05Preview, chassis::OledDebugSource::hc05, hc05PreviewAt);
    }
    hc05Preview = {};
}

void expireHc05Frame(uint32_t now)
{
    if (hc05Preview.size && now - hc05PreviewAt >= hc05PreviewGapMs) {
        finishHc05Preview(false);
        receivers[static_cast<unsigned>(WirelessSource::hc05)].lines.reset();
    }
}

bool receiveFrame(std::string_view line, WirelessSource source, uint32_t frameEndMs)
{
    chassis::Jog jog;
    if (chassis::parseJog(line, jog)) {
        if (jog.direction == 'S') {
            stopMotion();
            oledDirection = 'S';
            oledStopAt = frameEndMs;
        } else if ((motionSource == WirelessSource::none || motionSource == source)
                   && HAL_GetTick() - frameEndMs < chassis::jogTimeoutMs) {
            manualJog.apply(jog, frameEndMs);
            motionSource = source;
            oledDirection = jog.direction;
        }
        return true;
    }

    if (source != WirelessSource::esp) {
        return false;
    }

    chassis::OledDebugData preview{};
    if (chassis::parseOledDebugData(line, preview)) {
        publishOledData(preview, chassis::OledDebugSource::ble, frameEndMs);
        return false;
    }
    if (chassis::parseWirelessStatus(line, espRadio)) {
        lastEspReport = frameEndMs;
        espSeen = true;
        return false;
    }

    uint32_t id = 0;
    if (line.substr(0, 5) == "PING," && chassis::parseInteger(line.substr(5), id)
        && pongCount < pendingPongs.size()) {
        pendingPongs[(pongHead + pongCount) % pendingPongs.size()] = id;
        ++pongCount;
    }
    return false;
}

void sampleEncoders(uint32_t now)
{
    const uint32_t elapsed = now - lastEncoderSample;
    if (elapsed < encoderPeriodMs) {
        return;
    }
    lastEncoderSample = now;
    for (std::size_t i = 0; i < wheels.size(); ++i) {
        const auto& wheel = wheels[i];
        auto& state = encoders[i];
        if (state.ready) {
            const uint32_t current = __HAL_TIM_GET_COUNTER(wheel.encoder);
            state.sample = chassis::EncoderReading::measure(
                state.previous, current, wheel.counterWidth, wheel.encoderSign, elapsed);
            state.previous = current;
        }
    }
}

int formatReport()
{
    int measured[4];
    const uint32_t period = __HAL_TIM_GET_AUTORELOAD(&htim1) + 1;
    for (std::size_t i = 0; i < wheels.size(); ++i) {
        const int duty = __HAL_TIM_GET_COMPARE(&htim1, wheels[i].channel) * 100 / period;
        measured[i] = wheelDuty[i] < 0 ? -duty : duty;
    }
    const int statusSize = std::snprintf(txFrame, sizeof(txFrame), "S,%d,%d,%d,%d,%d,%u,%u,%u\n",
        HAL_GPIO_ReadPin(STBY_GPIO_Port, STBY_Pin) == GPIO_PIN_SET,
        measured[0], measured[1], measured[2], measured[3],
        static_cast<unsigned>(__HAL_TIM_GET_COMPARE(&htim8, TIM_CHANNEL_1)),
        static_cast<unsigned>(__HAL_TIM_GET_COMPARE(&htim8, TIM_CHANNEL_2)),
        static_cast<unsigned>(__HAL_TIM_GET_COMPARE(&htim8, TIM_CHANNEL_3)));
    if (statusSize <= 0 || static_cast<std::size_t>(statusSize) >= sizeof(txFrame)) {
        return 0;
    }

    char rates[4][12];
    for (std::size_t i = 0; i < wheels.size(); ++i) {
        const auto& sample = encoders[i].sample;
        std::optional<int32_t> rate;
        if (sample) {
            rate = reportRpm ? sample->rpmTenths(wheels[i].countsPerWheelTurn)
                             : std::optional<int32_t>(sample->countsPerSecond());
        }
        if (rate) {
            std::snprintf(rates[i], sizeof(rates[i]), "%" PRId32, *rate);
        } else {
            std::snprintf(rates[i], sizeof(rates[i]), "NA");
        }
    }
    const int encoderSize = std::snprintf(txFrame + statusSize, sizeof(txFrame) - statusSize,
        "E,%s,%s,%s,%s,%s\n", reportRpm ? "RPM10" : "CPS", rates[0], rates[1], rates[2], rates[3]);
    return encoderSize > 0 ? statusSize + encoderSize : 0;
}

void serviceTx(uint32_t now)
{
    if (txBusy) {
        return;
    }
    if (now - lastReport >= reportPeriodMs) {
        if (startTx(formatReport())) {
            lastReport = now;
        }
    } else if (pongCount) {
        const int size = std::snprintf(txFrame, sizeof(txFrame), "PONG,%" PRIu32 ",STM\n",
                                       pendingPongs[pongHead]);
        if (startTx(size)) {
            pongHead = (pongHead + 1) % pendingPongs.size();
            --pongCount;
        }
    }
}

constexpr unsigned lossBit(WirelessSource source)
{
    return 1U << static_cast<unsigned>(source);
}

void startRx(WirelessSource source)
{
    auto& receiver = receivers[static_cast<unsigned>(source)];
    if (HAL_UART_Receive_IT(receiver.uart, &receiver.byte, 1) == HAL_ERROR) {
        rxLost.fetch_or(lossBit(source));
    }
}

void recoverRx()
{
    const unsigned lost = rxLost.exchange(0);
    if (lost == 0) {
        return;
    }
    stopMotion();
    oledDirection = 0;
    hc05Preview = {};
    rxTail = rxHead.load();
    if (lost & lossBit(WirelessSource::esp)) {
        espSeen = false;
    }
    for (const auto source : {WirelessSource::esp, WirelessSource::hc05}) {
        // Clearing the shared queue may have dropped part of either line.
        receivers[static_cast<unsigned>(source)].lines.discardLine();
        if (lost & lossBit(source)) {
            startRx(source);
        }
    }
}

} // namespace

void ChassisApp_Init(void)
{
    HAL_GPIO_WritePin(STBY_GPIO_Port, STBY_Pin, GPIO_PIN_RESET);
    pwmReady = true;
    for (std::size_t i = 0; i < wheels.size(); ++i) {
        const auto& wheel = wheels[i];
        __HAL_TIM_SET_COMPARE(&htim1, wheel.channel, 0);
        pwmReady &= HAL_TIM_PWM_Start(&htim1, wheel.channel) == HAL_OK;
        auto& state = encoders[i];
        state.ready = HAL_TIM_Encoder_Start(wheel.encoder, TIM_CHANNEL_ALL) == HAL_OK;
        if (state.ready) {
            state.previous = __HAL_TIM_GET_COUNTER(wheel.encoder);
        }
    }
    lastEncoderSample = HAL_GetTick();
    lastReport = lastEncoderSample;
    startRx(WirelessSource::esp);
    startRx(WirelessSource::hc05);
}

void ChassisApp_Run(void)
{
    recoverRx();
    updateMotion(HAL_GetTick());
    for (unsigned count = 0; count < rxRing.size() && rxTail != rxHead && !rxLost; ++count) {
        const unsigned tail = rxTail;
        const auto byte = rxRing[tail];
        rxTail = (tail + 1) % rxRing.size();
        const bool fromHc05 = byte.source == WirelessSource::hc05;
        if (fromHc05) {
            expireHc05Frame(byte.receivedMs);
        }
        const uint8_t parserByte = fromHc05 && byte.value == ';' ? '\n' : byte.value;
        bool jogFrame = false;
        auto& lines = receivers[static_cast<unsigned>(byte.source)].lines;
        lines.feed(&parserByte, 1, [&](std::string_view line) {
            jogFrame = receiveFrame(line, byte.source, byte.receivedMs);
        });
        if (fromHc05) {
            if (parserByte == '\n') {
                finishHc05Preview(jogFrame);
            } else {
                hc05Preview.append(static_cast<char>(byte.value));
                hc05PreviewAt = byte.receivedMs;
            }
        }
    }
    recoverRx();
    const uint32_t now = HAL_GetTick();
    expireHc05Frame(now);
    updateMotion(now);
    sampleEncoders(now);
    serviceTx(now);
    if (hc05Received.exchange(false)) {
        lastHc05Activity = now;
        hc05Active = true;
    }
    hc05Active = hc05Active && now - lastHc05Activity < hc05ActivityMs;
    espSeen = espSeen && now - lastEspReport < chassis::wirelessHeartbeatTimeoutMs;
    chassis::OledDebugView debug{};
    if (now - oledDataAt < oledDataHoldMs) {
        debug.data = oledData.view();
        debug.source = oledSource;
        debug.truncated = oledData.truncated;
    } else {
        oledData = {};
    }
    if ((pwmReady && motionSource != WirelessSource::none)
        || (oledDirection == 'S' && now - oledStopAt < oledStopHoldMs)) {
        debug.direction = oledDirection;
    } else {
        oledDirection = 0;
    }
    chassis::runConnectionDisplay(now, {
        hc05Active, espSeen, espSeen && espRadio.bleConnected, espSeen && espRadio.wifiConnected,
    }, debug);
}

extern "C" void HAL_UART_RxCpltCallback(UART_HandleTypeDef* uart)
{
    if (uart != &huart2 && uart != &huart4) {
        return;
    }
    const auto source = uart == &huart4 ? WirelessSource::hc05 : WirelessSource::esp;
    if (uart == &huart4) {
        hc05Received = true;
    }
    // CubeMX assigns both RX interrupts the same preemption priority.
    const unsigned head = rxHead;
    const unsigned next = (head + 1) % rxRing.size();
    if (next == rxTail) {
        rxLost.fetch_or(lossBit(source));
    } else {
        const auto value = receivers[static_cast<unsigned>(source)].byte;
        rxRing[head] = {value, source, HAL_GetTick()};
        rxHead = next;
    }
    startRx(source);
}

extern "C" void HAL_UART_TxCpltCallback(UART_HandleTypeDef* uart)
{
    if (uart == &huart2) {
        txBusy = false;
    }
}

extern "C" void HAL_UART_ErrorCallback(UART_HandleTypeDef* uart)
{
    if (uart == &huart2 || uart == &huart4) {
        const auto source = uart == &huart4 ? WirelessSource::hc05 : WirelessSource::esp;
        rxLost.fetch_or(lossBit(source));
        startRx(source);
    }
}

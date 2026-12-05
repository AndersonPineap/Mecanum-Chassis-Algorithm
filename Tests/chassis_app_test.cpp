#include "chassis_app.h"
#include "check.hpp"
#include "connection_screen.hpp"
#include "oled_debug_protocol.hpp"
#include "tim.h"
#include "usart.h"

#include <string>
#include <string_view>

TIM_HandleTypeDef htim1{8399}, htim2{0xffffffff}, htim3{65535}, htim4{65535},
                   htim5{0xffffffff}, htim8{19999};
GPIO_TypeDef directionPort, standbyPort;
UART_HandleTypeDef huart2, huart4;

namespace {

uint32_t tick = 1000;
uint8_t* rxData = nullptr;
uint8_t* hc05Data = nullptr;
chassis::ConnectionStatus display{};
std::string displayData;
chassis::OledDebugSource displaySource{};
char displayDirection = 0;
bool displayTruncated = false;
const uint8_t* txData = nullptr;
uint16_t txSize = 0;
unsigned startedPwm = 0;
unsigned startedEncoders = 0;
bool failPwm = false;
bool failEncoder = false;
bool failNextTx = false;
unsigned driverEnables = 0;

void runAt(uint32_t now)
{
    tick = now;
    ChassisApp_Run();
}

void feed(std::string_view data, UART_HandleTypeDef& uart = huart2)
{
    auto& destination = &uart == &huart4 ? hc05Data : rxData;
    for (const unsigned char byte : data) {
        CHECK(destination);
        *destination = byte;
        destination = nullptr;
        HAL_UART_RxCpltCallback(&uart);
    }
}

std::string_view transmitting()
{
    CHECK(txData);
    return {reinterpret_cast<const char*>(txData), txSize};
}

void completeTx()
{
    CHECK(txData);
    txData = nullptr;
    HAL_UART_TxCpltCallback(&huart2);
}

void checkStopped()
{
    CHECK(HAL_GPIO_ReadPin(STBY_GPIO_Port, STBY_Pin) == GPIO_PIN_RESET);
    CHECK(htim1.compare == std::array<uint32_t, 4>{});
    CHECK(directionPort.pins == 0);
}

void checkApplication()
{
    using namespace std::string_view_literals;

    feed("J,L,12\r\n");
    runAt(1000);
    CHECK(HAL_GPIO_ReadPin(STBY_GPIO_Port, STBY_Pin) == GPIO_PIN_SET);
    CHECK(htim1.compare == std::array<uint32_t, 4>{1008, 1008, 1008, 1008});
    CHECK(directionPort.pins == (LF2_Pin | RF1_Pin | LB1_Pin | RB2_Pin));

    runAt(1180);
    htim2.counter = 2;
    htim3.counter = 65534;
    htim4.counter = 3;
    htim5.counter = 0xffffffff;
    runAt(1200);
    CHECK(transmitting() == "S,1,-12,12,12,-12,0,0,0\nE,CPS,100,-100,150,-50\n");

    // The existing status buffer is still in use while RX accepts probes and malformed commands.
    feed("PING,4294967295\nPING,7\nJ,F,25\nJ,B,12\0tail\n"sv);
    runAt(1349);
    CHECK(HAL_GPIO_ReadPin(STBY_GPIO_Port, STBY_Pin) == GPIO_PIN_SET);
    runAt(1350);
    checkStopped();
    CHECK(transmitting() == "S,1,-12,12,12,-12,0,0,0\nE,CPS,100,-100,150,-50\n");
    completeTx();
    failNextTx = true;
    runAt(1350);
    CHECK(!txData);
    runAt(1350);
    CHECK(transmitting() == "PONG,4294967295,STM\n");
    completeTx();
    runAt(1350);
    CHECK(transmitting() == "PONG,7,STM\n");
    completeTx();

    feed("J,2,20\n");
    runAt(1351);
    CHECK(htim1.compare == std::array<uint32_t, 4>{0, 1680, 0, 0});
    feed("J,S,0\n");
    runAt(1352);
    checkStopped();

    feed("J,F,4\nJ,");
    runAt(1353);
    CHECK(HAL_GPIO_ReadPin(STBY_GPIO_Port, STBY_Pin) == GPIO_PIN_SET);
    rxData = nullptr;
    HAL_UART_ErrorCallback(&huart2);
    feed("F,10\nJ,F,8\n");
    runAt(1354);
    checkStopped();
    feed("\nJ,3,5\n");
    runAt(1355);
    CHECK(htim1.compare == std::array<uint32_t, 4>{0, 0, 420, 0});
    feed(std::string(128, 'x'));
    runAt(1356);
    checkStopped();

    // An old complete command must not re-enable the driver if the main loop was delayed.
    const auto previousEnables = driverEnables;
    feed("\nJ,F,8\n");
    runAt(1706);
    checkStopped();
    CHECK(driverEnables == previousEnables);
    CHECK(transmitting() == "S,0,0,0,0,0,0,0,0\nE,CPS,NA,NA,NA,NA\n");
    completeTx();

    htim2.counter += 5;
    runAt(1726);
    runAt(1906);
    CHECK(transmitting() == "S,0,0,0,0,0,0,0,0\nE,CPS,0,0,0,0\n");
    completeTx();
}

void checkWirelessStatus()
{
    runAt(1100);
    CHECK(display == chassis::ConnectionStatus{false, false, false, false});
    feed("W,1,0\n");
    feed("W,0,1\nPING,7\n", huart4);
    runAt(1100);
    CHECK(display == chassis::ConnectionStatus{true, true, true, false});
    checkStopped();

    feed("J,F,5\n");
    runAt(1101);
    CHECK(driverEnables == 1);
    runAt(1300);
    feed("W,0,1\n");
    runAt(1300);
    CHECK(display == chassis::ConnectionStatus{true, true, false, true});
    runAt(1450);
    checkStopped(); // The heartbeat does not renew the motion timeout.

    runAt(2799);
    feed("W,1,2\nW,0,0,1\n");
    runAt(2799);
    CHECK(display == chassis::ConnectionStatus{true, true, false, true});
    runAt(2800);
    CHECK(display == chassis::ConnectionStatus{true, false, false, false});
    runAt(3100);
    CHECK(display == chassis::ConnectionStatus{false, false, false, false});

    hc05Data = nullptr;
    HAL_UART_ErrorCallback(&huart4);
    runAt(3100);
    feed("X", huart4);
    feed("\nW,1,1\n");
    runAt(3101);
    CHECK(display == chassis::ConnectionStatus{true, true, true, true});
    checkStopped();
}

void checkHc05Jog()
{
    feed("J,", huart4);
    feed("F,8\n");
    runAt(1000);
    checkStopped();

    feed("F,8;", huart4);
    runAt(1001);
    CHECK(htim1.compare == std::array<uint32_t, 4>{672, 672, 672, 672});
    CHECK(display == chassis::ConnectionStatus{true, false, false, false});
    CHECK(displayDirection == 'F' && displayData.empty());

    feed("J,B,20\n");
    feed("J,F,21;", huart4);
    runAt(1100);
    CHECK(htim1.compare == std::array<uint32_t, 4>{672, 672, 672, 672});

    feed("J,F,8;", huart4);
    runAt(1250);
    runAt(1449);
    CHECK(HAL_GPIO_ReadPin(STBY_GPIO_Port, STBY_Pin) == GPIO_PIN_SET);
    runAt(1450);
    checkStopped();
    CHECK(displayDirection == 0);

    feed("J,F,10\r\n", huart4);
    runAt(1451);
    CHECK(htim1.compare == std::array<uint32_t, 4>{840, 840, 840, 840});
    feed("J,S,0\n");
    runAt(1452);
    checkStopped();
    CHECK(displayDirection == 'S');

    feed("J,B,5\n");
    runAt(1453);
    CHECK(htim1.compare == std::array<uint32_t, 4>{420, 420, 420, 420});
    feed("J,F,10;J,S,0;", huart4);
    runAt(1454);
    checkStopped();

    const auto previousEnables = driverEnables;
    feed("J,F,8;", huart4);
    runAt(1804);
    checkStopped();
    CHECK(driverEnables == previousEnables);

    feed("J,L,7;J,", huart4);
    runAt(1805);
    CHECK(HAL_GPIO_ReadPin(STBY_GPIO_Port, STBY_Pin) == GPIO_PIN_SET);
    hc05Data = nullptr;
    HAL_UART_ErrorCallback(&huart4);
    feed("F,10;J,F,10;", huart4);
    runAt(1806);
    checkStopped();
    feed(";J,R,6;", huart4);
    runAt(1807);
    CHECK(htim1.compare == std::array<uint32_t, 4>{504, 504, 504, 504});
    feed(std::string(128, 'x'), huart4);
    runAt(1808);
    checkStopped();
}

void checkOledPreview()
{
    using namespace std::string_view_literals;
    feed("Hello", huart4);
    runAt(1039);
    CHECK(displayData.empty());
    runAt(1040);
    CHECK(displayData == "Hello" && displaySource == chassis::OledDebugSource::hc05);

    // A BLE preview containing a complete motor command must still be display data.
    chassis::OledDebugData data{};
    constexpr auto payload = "J,F,10\n\0\xff"sv;
    for (const char byte : payload) {
        data.append(byte);
    }
    data.truncated = true;
    chassis::OledDebugFrame frame{};
    const auto length = chassis::encodeOledDebugData(frame, data);
    feed(std::string_view(frame.data(), length));
    runAt(1041);
    CHECK(displayData == payload && displaySource == chassis::OledDebugSource::ble);
    CHECK(displayDirection == 0 && displayTruncated);
    checkStopped();

    feed("D,0,Z0\nW,1,0\nPING,7\n");
    runAt(1042);
    CHECK(displayData == payload);
    runAt(5040);
    CHECK(displayData.empty());

    feed(std::string(40, 'x') + "\r\n", huart4);
    runAt(5041);
    CHECK(displayData == std::string(chassis::oledDataCapacity, 'x') && displayTruncated);
    checkStopped();

    feed("J,Q,10", huart4);
    runAt(5081);
    CHECK(displayData == "J,Q,10" && displayDirection == 0);
    checkStopped();
    feed(";J,L,10;", huart4);
    runAt(5082);
    CHECK(displayDirection == 'L');
    feed("J,S,0;", huart4);
    runAt(5083);
    CHECK(displayDirection == 'S');
    checkStopped();

    feed("Text without a terminator", huart4);
    runAt(5123);
    feed("J,Q,10;", huart4);
    runAt(5124);
    CHECK(displayData == "Text without a terminator" && displayDirection == 'Q');
    feed("J,S,0;", huart4);
    runAt(5125);
    checkStopped();
}

} // namespace

void chassis::runConnectionDisplay(uint32_t, ConnectionStatus status, OledDebugView debug)
{
    display = status;
    displayData = debug.data;
    displaySource = debug.source;
    displayDirection = debug.direction;
    displayTruncated = debug.truncated;
}

HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef* timer, uint32_t channel)
{
    CHECK(timer == &htim1 && channel == 4 * startedPwm);
    CHECK(HAL_GPIO_ReadPin(STBY_GPIO_Port, STBY_Pin) == GPIO_PIN_RESET);
    ++startedPwm;
    return failPwm && channel == TIM_CHANNEL_2 ? HAL_ERROR : HAL_OK;
}

HAL_StatusTypeDef HAL_TIM_Encoder_Start(TIM_HandleTypeDef* timer, uint32_t channel)
{
    const std::array<TIM_HandleTypeDef*, 4> timers{&htim2, &htim3, &htim4, &htim5};
    CHECK(channel == TIM_CHANNEL_ALL && startedEncoders < timers.size());
    CHECK(timer == timers[startedEncoders]);
    ++startedEncoders;
    return failEncoder && timer == &htim3 ? HAL_ERROR : HAL_OK;
}

void HAL_GPIO_WritePin(GPIO_TypeDef* port, uint16_t pin, GPIO_PinState value)
{
    if (value == GPIO_PIN_SET) {
        if (port == STBY_GPIO_Port && pin == STBY_Pin) {
            ++driverEnables;
        }
        port->pins |= pin;
    } else {
        port->pins &= ~pin;
    }
}

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef* port, uint16_t pin)
{
    return port->pins & pin ? GPIO_PIN_SET : GPIO_PIN_RESET;
}

uint32_t HAL_GetTick() { return tick; }

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef* uart, uint8_t* data, uint16_t size)
{
    CHECK((uart == &huart2 || uart == &huart4) && size == 1);
    auto& destination = uart == &huart4 ? hc05Data : rxData;
    if (destination) {
        return HAL_BUSY;
    }
    destination = data;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Transmit_IT(UART_HandleTypeDef* uart, const uint8_t* data, uint16_t size)
{
    CHECK(uart == &huart2 && size > 0);
    CHECK(!txData);
    if (failNextTx) {
        failNextTx = false;
        return HAL_BUSY;
    }
    txData = data;
    txSize = size;
    return HAL_OK;
}

int main(int argc, char** argv)
{
    const std::string_view scenario = argc == 2 ? argv[1] : "";
    failPwm = scenario == "pwm-failure";
    failEncoder = scenario == "encoder-failure";
    standbyPort.pins = STBY_Pin;
    htim1.compare.fill(111);
    ChassisApp_Init();
    CHECK(startedPwm == 4 && startedEncoders == 4);
    checkStopped();

    if (failPwm) {
        feed("J,F,10\n");
        runAt(1010);
        checkStopped();
        CHECK(driverEnables == 0);
    } else if (failEncoder) {
        feed("J,F,10\n");
        runAt(1200);
        CHECK(transmitting() == "S,1,10,10,10,10,0,0,0\nE,CPS,0,NA,0,0\n");
        completeTx();
    } else if (scenario == "wireless-status") {
        checkWirelessStatus();
    } else if (scenario == "hc05-jog") {
        checkHc05Jog();
    } else if (scenario == "oled-preview") {
        checkOledPreview();
    } else {
        checkApplication();
    }
}

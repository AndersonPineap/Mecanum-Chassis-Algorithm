#include "check.hpp"
#include "connection_screen.hpp"
#include "i2c.h"
#include "oled_startup.hpp"

#include <algorithm>
#include <fstream>
#include <string_view>

I2C_HandleTypeDef hi2c1;

namespace {

chassis::OledFrame received{};
std::size_t windowOffset = 0;
std::size_t firstColumn = 0, lastColumn = 0, firstPage = 0, lastPage = 0;
unsigned writes = 0;
uint32_t transferUs = 0;
bool enabled = false;
bool failData = false;
bool dataFailed = false;

constexpr chassis::ConnectionStatus online{true, true, true, false}, offline{};
constexpr chassis::OledDebugView hello{"Hello 42", chassis::OledDebugSource::ble};
constexpr chassis::OledDebugView leftArrow{{}, chassis::OledDebugSource::hc05, 'L'};

bool pixel(const chassis::OledFrame& frame, int x, int y)
{
    return (frame[(y / 8) * chassis::oledWidth + x] & (1u << (y % 8))) != 0;
}

unsigned litPixels(const chassis::OledFrame& frame, int x0 = 0, int y0 = 0,
                   int x1 = chassis::oledWidth, int y1 = chassis::oledHeight)
{
    unsigned count = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            count += pixel(frame, x, y);
        }
    }
    return count;
}

void checkAnimation()
{
    chassis::OledFrame frame{};
    chassis::renderOledStartupFrame(frame, 0);
    CHECK(litPixels(frame, 0, 0, 128, 9) > 0 && litPixels(frame, 0, 55) > 0);
    CHECK(litPixels(frame, 15, 10, 113, 54) == 0);

    chassis::renderOledStartupFrame(frame, 1000);
    CHECK(litPixels(frame, 32, 17, 96, 45) > 200 && litPixels(frame, 0, 46) == 0);
    CHECK(pixel(frame, 64, 44));
    chassis::renderOledStartupFrame(frame, 1100);
    CHECK(litPixels(frame, 29, 46, 39, 60) > 0 && litPixels(frame, 41, 46) == 0);
    chassis::renderOledStartupFrame(frame, 1225);
    CHECK(litPixels(frame, 41, 46, 51, 60) > 0 && litPixels(frame, 53, 46) == 0);
    chassis::renderOledStartupFrame(frame, 1800);
    CHECK(pixel(frame, 64, 33) && !pixel(frame, 64, 44));
    CHECK(litPixels(frame, 89, 46, 99, 60) > 0);

    chassis::renderOledStartupFrame(frame, chassis::oledStartupIntroMs);
    const auto morphEnd = frame;
    chassis::renderOledLoadingFrame(frame, 0);
    CHECK(frame == morphEnd);
    const auto title = litPixels(frame, 0, 46);
    chassis::renderOledLoadingFrame(frame, chassis::oledStartupFrameIntervalMs);
    CHECK(frame != morphEnd && litPixels(frame, 0, 46) == title);

    const auto bright = litPixels(frame);
    chassis::renderOledLoadingFrame(frame, chassis::oledStartupFrameIntervalMs,
                                   chassis::oledStartupFadeMs / 2);
    const auto half = litPixels(frame);
    CHECK(half > 0 && half < bright);
    chassis::renderOledLoadingFrame(frame, 0, chassis::oledStartupFadeMs);
    CHECK(litPixels(frame) == 0);
}

void step(uint32_t& nowUs, chassis::ConnectionStatus status, chassis::OledDebugView debug = {})
{
    transferUs = 0;
    const unsigned before = writes;
    const bool wasEnabled = enabled;
    chassis::runConnectionDisplay(nowUs / 1000, status, debug);
    CHECK(writes - before <= (wasEnabled && enabled ? 1 : 2));
    nowUs += std::max(transferUs, 100u);
}

void checkDebugFrames()
{
    chassis::OledFrame frame{}, first{};
    chassis::renderOledDebugScreen(first, offline, {}, 0);
    unsigned preceding = litPixels(first);
    for (uint32_t phase = 1; phase <= 3; ++phase) {
        chassis::renderOledDebugScreen(frame, offline, {}, phase * 300);
        CHECK(litPixels(frame) == preceding + 16);
        preceding = litPixels(frame);
    }
    chassis::renderOledDebugScreen(frame, offline, {}, 1200);
    CHECK(frame == first && litPixels(first, 12, 20, 88, 45) > 100);
    chassis::renderOledDebugScreen(frame, online, {}, 0);
    CHECK((frame != first) == chassis::oledShowEsp32);

    chassis::renderOledDebugScreen(frame, offline, hello, 0);
    CHECK(litPixels(frame, 5, 17, 60, 30) > 55);
    const auto original = frame;
    chassis::renderOledDebugScreen(frame, offline,
        {std::string_view("\0\xff", 2), chassis::OledDebugSource::ble, 0, true}, 0);
    CHECK(frame != original && litPixels(frame, 94, 0, 128, 16) > 0);

    constexpr char directions[] = {'F', 'B', 'L', 'R', 'Q', 'E', 'S', '1', '2', '3', '4'};
    std::array<chassis::OledFrame, std::size(directions)> icons{};
    for (std::size_t i = 0; i < icons.size(); ++i) {
        auto view = hello;
        view.direction = directions[i];
        chassis::renderOledDebugScreen(icons[i], offline, view, 0);
        CHECK(litPixels(icons[i], 44, 17, 85, 51) > 65);
        CHECK(litPixels(icons[i], 40, 51, 87, 64) > 0);
        CHECK(std::find(icons.begin(), icons.begin() + i, icons[i]) == icons.begin() + i);
    }
    CHECK(pixel(icons[0], 64, 19) && pixel(icons[1], 64, 49));
    CHECK(pixel(icons[2], 49, 34) && pixel(icons[3], 79, 34));
    CHECK(!pixel(icons[4], 64, 34) && !pixel(icons[5], 64, 34) && pixel(icons[6], 64, 34));
}

void checkDisplay(bool earlyData)
{
    using chassis::runConnectionDisplay;
    hi2c1.busy = true;
    runConnectionDisplay(0, offline, earlyData ? hello : chassis::OledDebugView{});
    CHECK(writes == 0);
    hi2c1.busy = false;
    runConnectionDisplay(999, offline);
    CHECK(writes == 0);

    received.fill(0xff); // A reset can leave previous pixels in the powered OLED.
    uint32_t nowUs = 1000000;
    step(nowUs, offline);
    CHECK(writes == 2 && !enabled);
    while (!enabled && nowUs < 1250000) {
        step(nowUs, offline);
    }
    chassis::OledFrame firstFrame{};
    chassis::renderOledStartupFrame(firstFrame, 0);
    CHECK(enabled && received == firstFrame);

    const auto bootDeadline = nowUs + (chassis::oledStartupIntroMs + 1100) * 1000;
    bool sawBlack = false;
    while (nowUs < bootDeadline) {
        step(nowUs, offline, earlyData ? hello : chassis::OledDebugView{});
        sawBlack |= received == chassis::OledFrame{};
    }
    CHECK(sawBlack && pixel(received, 5, 16));
    chassis::OledFrame expected{};
    if (earlyData) {
        chassis::renderOledDebugScreen(expected, offline, hello, 0);
        CHECK(received == expected);
    } else {
        const auto firstWaiting = received;
        const auto dotsDeadline = nowUs + 360000;
        while (nowUs < dotsDeadline) {
            step(nowUs, offline);
        }
        CHECK(received != firstWaiting);
    }

    const auto previewDeadline = nowUs + 180000;
    while (nowUs < previewDeadline) {
        step(nowUs, online, hello);
    }
    chassis::renderOledDebugScreen(expected, online, hello, 0);
    CHECK(received == expected);
    const unsigned unchangedWrites = writes;
    const auto stableDeadline = nowUs + 90000;
    while (nowUs < stableDeadline) {
        step(nowUs, offline, hello);
    }
    CHECK(writes == unchangedWrites && received == expected);

    failData = true;
    const auto retryDeadline = nowUs + 250000;
    while (!dataFailed && nowUs < retryDeadline) {
        step(nowUs, offline, leftArrow);
    }
    CHECK(dataFailed);
    failData = false;
    step(nowUs, offline, leftArrow);
    CHECK(!enabled);
    while (!enabled && nowUs < retryDeadline) {
        step(nowUs, offline, leftArrow);
    }
    chassis::renderOledDebugScreen(expected, offline, leftArrow, 0);
    CHECK(enabled && received == expected);
}

} // namespace

HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef* bus, uint16_t address,
                                         uint8_t* data, uint16_t size, uint32_t timeout)
{
    CHECK(bus == &hi2c1 && !bus->busy && timeout == 5);
    ++writes;
    transferUs += (size + 1) * 90u + 20u; // Approximate 100 kHz I2C duration.
    if (address == 0x3c << 1) {
        return HAL_ERROR;
    }
    CHECK(address == 0x3d << 1 && size >= 2);
    const auto columns = lastColumn - firstColumn + 1;
    const auto windowSize = (lastPage - firstPage + 1) * columns;
    if (data[0] == 0x40) {
        CHECK(size <= 17 && windowOffset + size - 1 <= windowSize);
        if (failData) {
            dataFailed = true;
            return HAL_ERROR;
        }
        for (uint16_t i = 1; i < size; ++i, ++windowOffset) {
            const auto page = firstPage + windowOffset / columns;
            const auto column = firstColumn + windowOffset % columns;
            received[page * chassis::oledWidth + column] = data[i];
        }
    } else {
        CHECK(data[0] == 0x00);
        if (data[1] == 0xae) {
            enabled = false;
        } else if (data[1] == 0xaf) {
            CHECK(windowOffset == windowSize);
            enabled = true;
        } else {
            CHECK(size == 7 && data[1] == 0x21 && data[4] == 0x22);
            CHECK(data[2] <= data[3] && data[3] < 128 && data[5] <= data[6] && data[6] < 8);
            firstColumn = data[2];
            lastColumn = data[3];
            firstPage = data[5];
            lastPage = data[6];
            windowOffset = 0;
        }
    }
    return HAL_OK;
}

int main(int argc, char** argv)
{
    const std::string_view scenario = argc > 1 ? argv[1] : "waiting";
    CHECK(scenario == "waiting" || scenario == "early-data");
    checkAnimation();
    checkDebugFrames();
    checkDisplay(scenario == "early-data");

    if (argc == 3) {
        std::ofstream preview(argv[2], std::ios::binary);
        chassis::OledFrame animation{};
        for (uint32_t t = 0; t < chassis::oledStartupIntroMs; t += 50) {
            chassis::renderOledStartupFrame(animation, t);
            preview.write(reinterpret_cast<const char*>(animation.data()), animation.size());
        }
        for (uint32_t t = 0; t < 1400; t += 50) {
            chassis::renderOledLoadingFrame(animation, t);
            preview.write(reinterpret_cast<const char*>(animation.data()), animation.size());
        }
        for (uint32_t t = 0; t < chassis::oledStartupFadeMs + 100; t += 50) {
            chassis::renderOledLoadingFrame(animation, 1400, t);
            preview.write(reinterpret_cast<const char*>(animation.data()), animation.size());
        }
        for (const auto view : {chassis::OledDebugView{}, hello, leftArrow,
                               chassis::OledDebugView{{}, chassis::OledDebugSource::hc05, 'Q'}}) {
            chassis::renderOledDebugScreen(animation, offline, view, 900);
            preview.write(reinterpret_cast<const char*>(animation.data()), animation.size());
        }
        CHECK(preview);
    }
}

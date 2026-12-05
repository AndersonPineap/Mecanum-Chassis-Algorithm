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
constexpr chassis::ConnectionStatus espOnly{false, true, false, false};
constexpr chassis::ConnectionStatus hc05Only{true, false, false, false};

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

void step(uint32_t& nowUs, chassis::ConnectionStatus status)
{
    transferUs = 0;
    const unsigned before = writes;
    const bool wasEnabled = enabled;
    chassis::runConnectionDisplay(nowUs / 1000, status);
    CHECK(writes - before <= (wasEnabled && enabled ? 1 : 2));
    nowUs += std::max(transferUs, 100u);
}

void checkDisplay(chassis::ConnectionStatus trigger, bool earlyHc05)
{
    using chassis::runConnectionDisplay;
    hi2c1.busy = true;
    runConnectionDisplay(0, earlyHc05 ? hc05Only : offline);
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

    const auto introEnds = nowUs + 1000 * chassis::oledStartupIntroMs;
    const auto waitUntil = introEnds + (earlyHc05 ? 95000 : 1500000);
    const auto waitingStatus = chassis::oledShowEsp32 ? offline : espOnly;
    while (nowUs < waitUntil) {
        step(nowUs, waitingStatus);
    }
    CHECK(pixel(received, 29, 46) && !pixel(received, 5, 16));
    if (!earlyHc05) {
        const auto waitingFrame = received;
        const auto nextFrame = nowUs + 95000;
        while (nowUs < nextFrame) {
            step(nowUs, waitingStatus);
        }
        CHECK(received != waitingFrame && pixel(received, 29, 46) && !pixel(received, 5, 16));
    }

    const auto endingStatus = earlyHc05 ? offline : trigger;
    const auto fadeDeadline = nowUs + 800000;
    bool sawBlack = false;
    while (nowUs < fadeDeadline) {
        step(nowUs, endingStatus);
        sawBlack |= received == chassis::OledFrame{};
    }
    chassis::OledFrame expected{};
    chassis::renderConnectionScreen(expected, endingStatus);
    CHECK(sawBlack && received == expected);
    const unsigned unchangedWrites = writes;
    step(nowUs, endingStatus);
    CHECK(writes == unchangedWrites);
    if constexpr (!chassis::oledShowEsp32) {
        step(nowUs, {endingStatus.hc05Active, true, true, true});
        CHECK(writes == unchangedWrites && received == expected);
    }

    const auto changedStatus = earlyHc05 ? hc05Only : offline;
    failData = true;
    const auto retryDeadline = nowUs + 250000;
    while (!dataFailed && nowUs < retryDeadline) {
        step(nowUs, changedStatus);
    }
    CHECK(dataFailed);
    failData = false;
    step(nowUs, changedStatus);
    CHECK(!enabled);
    while (!enabled && nowUs < retryDeadline) {
        step(nowUs, changedStatus);
    }
    chassis::renderConnectionScreen(expected, changedStatus);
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
    const std::string_view scenario = argc > 1 ? argv[1] : "hc05";
    CHECK(scenario == "esp" || scenario == "hc05" || scenario == "early-hc05");
    CHECK(scenario != "esp" || chassis::oledShowEsp32);
    chassis::OledFrame active{}, inactive{};
    chassis::renderConnectionScreen(active, online);
    chassis::renderConnectionScreen(inactive, offline);
    CHECK(active != inactive && pixel(active, 5, 16));
    if constexpr (chassis::oledShowEsp32) {
        CHECK(pixel(active, 8, 57) && !pixel(active, 66, 57)); // Solid BLE and hollow Wi-Fi.
        CHECK(std::count_if(active.begin(), active.end(), [](auto byte) { return byte != 0; }) > 250);
    } else {
        chassis::OledFrame hc05Frame{};
        chassis::renderConnectionScreen(hc05Frame, hc05Only);
        CHECK(active == hc05Frame);
        CHECK(litPixels(active, 49, 22, 80, 38) > 0);
        CHECK(litPixels(active, 46, 41, 82, 54) > 0);
        CHECK(litPixels(active, 0, 58) == 0);
    }

    checkAnimation();
    checkDisplay(scenario == "esp" ? espOnly : hc05Only, scenario == "early-hc05");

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
        chassis::renderConnectionScreen(animation, scenario == "esp" ? espOnly : hc05Only);
        preview.write(reinterpret_cast<const char*>(animation.data()), animation.size());
        CHECK(preview);
    }
}

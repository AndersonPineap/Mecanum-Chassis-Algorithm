#include "connection_screen.hpp"
#include "oled_startup.hpp"
#include "i2c.h"

#include <algorithm>

namespace chassis {
namespace {

constexpr uint32_t retryPeriodMs = 1000;
constexpr uint32_t transferTimeoutMs = 5;
constexpr std::size_t chunkSize = 16;
constexpr std::size_t pageCount = oledHeight / 8;
constexpr uint32_t minLoadingMs = 2 * oledStartupFrameIntervalMs;
constexpr uint32_t blackHoldMs = 100;

enum class StartupStage { firstFrame, intro, loading, fade, status };

uint16_t address = 0;
uint32_t lastProbe = 0;
bool probed = false;
bool displayOn = false;
bool screenKnown = false;
bool framePending = false;
bool hc05WasHeard = false;
StartupStage stage = StartupStage::firstFrame;
uint32_t stageStart = 0;
uint32_t spinnerAtFade = 0;
uint32_t lastAnimationFrame = 0;
ConnectionStatus displayed{};
OledFrame frame{};
OledFrame screenContents{};
std::size_t nextPage = 0;
std::size_t offset = 0;
std::size_t endOffset = 0;

bool write(uint16_t device, uint8_t* bytes, std::size_t size)
{
    return !__HAL_I2C_GET_FLAG(&hi2c1, I2C_FLAG_BUSY)
        && HAL_I2C_Master_Transmit(&hi2c1, device, bytes, static_cast<uint16_t>(size),
                                   transferTimeoutMs) == HAL_OK;
}

void probeDisplay(uint32_t now)
{
    if (probed && now - lastProbe < retryPeriodMs) {
        return;
    }
    probed = true;
    lastProbe = now;
    uint8_t init[] = {
        0x00,               // I2C command stream
        0xae, 0xd5, 0x80,   // Display off, clock
        0xa8, oledHeight - 1, 0xd3, 0x00, 0x40, // Multiplex, offset, start line
        0x8d, 0x14, 0x20, 0x00, // Internal charge pump, horizontal addressing
        0xa1, 0xc8, 0xda, 0x12, // Segment and COM mapping for 128×64
        0x81, 0x7f, 0xd9, 0xf1, 0xdb, 0x40, // Contrast, precharge, VCOMH
        0x2e, 0xa4, 0xa6,   // Stop scroll, RAM image, normal polarity
    };
    for (uint16_t candidate : {0x3c, 0x3d}) {
        const uint16_t target = candidate << 1; // HAL expects the shifted address.
        if (write(target, init, sizeof(init))) {
            address = target;
            displayOn = false;
            screenKnown = false;
            framePending = false;
            return;
        }
    }
}

void setWindow(uint8_t firstColumn, uint8_t lastColumn, uint8_t firstPage, uint8_t lastPage)
{
    uint8_t window[] = {0x00, 0x21, firstColumn, lastColumn, 0x22, firstPage, lastPage};
    if (!write(address, window, sizeof(window))) {
        address = 0;
    }
}

void beginFrame()
{
    framePending = true;
    nextPage = 0;
    offset = endOffset = 0;
    if (!screenKnown) {
        // OLED RAM can still contain the old screen when only the MCU is reset.
        setWindow(0, oledWidth - 1, 0, pageCount - 1);
        endOffset = frame.size();
        nextPage = pageCount;
    }
}

void serviceFrame()
{
    if (offset < endOffset) {
        uint8_t packet[1 + chunkSize] = {0x40};
        const std::size_t count = std::min(chunkSize, endOffset - offset);
        std::copy_n(frame.data() + offset, count, packet + 1);
        if (write(address, packet, count + 1)) {
            offset += count;
        } else {
            address = 0;
        }
        return;
    }

    // Send a single changed span per page. The main loop handles one I2C
    // transaction at a time, leaving time for the chassis and UART on the 100 kHz bus.
    while (nextPage < pageCount) {
        const auto page = nextPage++;
        const auto pageStart = page * oledWidth;
        auto first = pageStart;
        auto last = pageStart + oledWidth;
        while (first < last && frame[first] == screenContents[first]) {
            ++first;
        }
        if (first == last) {
            continue;
        }
        while (frame[last - 1] == screenContents[last - 1]) {
            --last;
        }
        setWindow(first - pageStart, last - pageStart - 1, page, page);
        offset = first;
        endOffset = last;
        return;
    }
    screenContents = frame;
    screenKnown = true;
    framePending = false;
}

} // namespace

void runConnectionDisplay(uint32_t now, ConnectionStatus status)
{
    if constexpr (!oledShowEsp32) {
        status = {status.hc05Active, false, false, false};
    }
    // Keep startup evidence from a single HC-05 byte even if its activity icon expires.
    hc05WasHeard |= status.hc05Active;
    if (!address) {
        probeDisplay(now);
        return;
    }
    if (framePending) {
        serviceFrame();
        return;
    }
    if (screenKnown && !displayOn) {
        uint8_t on[] = {0x00, 0xaf};
        displayOn = write(address, on, sizeof(on));
        if (!displayOn) {
            address = 0;
        } else if (stage == StartupStage::firstFrame) {
            stage = StartupStage::intro;
            stageStart = lastAnimationFrame = now;
        }
        return;
    }

    bool redraw = !screenKnown;
    uint32_t elapsed = now - stageStart;
    if (stage == StartupStage::intro && elapsed >= oledStartupIntroMs) {
        stage = StartupStage::loading;
        stageStart = now;
        elapsed = 0;
        redraw = true;
    } else if (stage == StartupStage::loading && elapsed >= minLoadingMs
               && (hc05WasHeard || status.espOnline)) {
        spinnerAtFade = elapsed;
        stage = StartupStage::fade;
        stageStart = now;
        elapsed = 0;
        redraw = true;
    } else if (stage == StartupStage::fade && elapsed >= oledStartupFadeMs + blackHoldMs) {
        stage = StartupStage::status;
        redraw = true;
    }

    if (stage == StartupStage::status) {
        if (!redraw && displayed == status) {
            return;
        }
        renderConnectionScreen(frame, status);
        displayed = status;
    } else {
        if (!redraw && now - lastAnimationFrame < oledStartupFrameIntervalMs) {
            return;
        }
        switch (stage) {
        case StartupStage::firstFrame: renderOledStartupFrame(frame, 0); break;
        case StartupStage::intro: renderOledStartupFrame(frame, elapsed); break;
        case StartupStage::loading: renderOledLoadingFrame(frame, elapsed); break;
        case StartupStage::fade: renderOledLoadingFrame(frame, spinnerAtFade, elapsed); break;
        case StartupStage::status: break;
        }
        lastAnimationFrame = now;
    }
    beginFrame();
}

} // namespace chassis

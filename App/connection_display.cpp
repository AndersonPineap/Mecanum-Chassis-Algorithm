#include "connection_screen.hpp"
#include "i2c.h"

#include <algorithm>

namespace chassis {
namespace {

constexpr uint32_t retryPeriodMs = 1000;
constexpr uint32_t transferTimeoutMs = 5;
constexpr std::size_t chunkSize = 16;

uint16_t address = 0;
uint32_t lastProbe = 0;
bool probed = false;
bool displayOn = false;
bool hasFrame = false;
ConnectionStatus displayed{};
OledFrame frame{};
std::size_t offset = frame.size();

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
            hasFrame = false;
            offset = frame.size();
            return;
        }
    }
}

} // namespace

void runConnectionDisplay(uint32_t now, ConnectionStatus status)
{
    if (!address) {
        probeDisplay(now);
        return;
    }

    if (offset < frame.size()) {
        // Service at most one short data transfer per chassis-loop iteration.
        uint8_t packet[1 + chunkSize] = {0x40};
        const std::size_t count = std::min(chunkSize, frame.size() - offset);
        std::copy_n(frame.data() + offset, count, packet + 1);
        if (write(address, packet, count + 1)) {
            offset += count;
        } else {
            address = 0;
        }
        return;
    }

    if (hasFrame && !displayOn) {
        uint8_t on[] = {0x00, 0xaf};
        displayOn = write(address, on, sizeof(on));
        if (!displayOn) {
            address = 0;
        }
        return;
    }
    if (hasFrame && displayed == status) {
        return;
    }

    uint8_t window[] = {0x00, 0x21, 0, oledWidth - 1, 0x22, 0, oledHeight / 8 - 1};
    if (!write(address, window, sizeof(window))) {
        address = 0;
        return;
    }
    renderConnectionScreen(frame, status);
    displayed = status;
    hasFrame = true;
    offset = 0;
}

} // namespace chassis

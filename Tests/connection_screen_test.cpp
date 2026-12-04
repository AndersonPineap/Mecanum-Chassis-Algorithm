#include "check.hpp"
#include "connection_screen.hpp"
#include "i2c.h"

#include <algorithm>
#include <fstream>

I2C_HandleTypeDef hi2c1;

namespace {

chassis::OledFrame received{};
std::size_t written = 0;
unsigned writes = 0;
unsigned windows = 0;
bool enabled = false;
bool failData = false;

bool pixel(const chassis::OledFrame& frame, int x, int y)
{
    return (frame[(y / 8) * chassis::oledWidth + x] & (1u << (y % 8))) != 0;
}

} // namespace

HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef* bus, uint16_t address,
                                         uint8_t* data, uint16_t size, uint32_t timeout)
{
    CHECK(bus == &hi2c1 && !bus->busy && timeout == 5);
    ++writes;
    if (address == 0x3c << 1) {
        return HAL_ERROR;
    }
    CHECK(address == 0x3d << 1 && size >= 2);
    if (data[0] == 0x40) {
        CHECK(size <= 17 && written + size - 1 <= received.size());
        if (failData) {
            return HAL_ERROR;
        }
        std::copy_n(data + 1, size - 1, received.data() + written);
        written += size - 1;
    } else {
        CHECK(data[0] == 0x00);
        if (data[1] == 0xae) {
            enabled = false;
        } else if (data[1] == 0xaf) {
            CHECK(written == received.size());
            enabled = true;
        } else {
            CHECK(size == 7 && data[1] == 0x21 && data[3] == 127 && data[4] == 0x22
                  && data[5] == 0 && data[6] == 7);
            ++windows;
            written = 0;
        }
    }
    return HAL_OK;
}

int main(int argc, char** argv)
{
    using chassis::runConnectionDisplay;
    constexpr chassis::ConnectionStatus online{true, true, true, false}, offline{};
    chassis::OledFrame active{}, inactive{};
    chassis::renderConnectionScreen(active, online);
    chassis::renderConnectionScreen(inactive, offline);
    CHECK(active != inactive && pixel(active, 5, 16));
    CHECK(pixel(active, 8, 57) && !pixel(active, 66, 57)); // Solid BLE and hollow Wi-Fi.
    CHECK(std::count_if(active.begin(), active.end(), [](auto byte) { return byte != 0; }) > 250);

    hi2c1.busy = true;
    runConnectionDisplay(0, online);
    CHECK(writes == 0);
    hi2c1.busy = false;
    runConnectionDisplay(999, online);
    CHECK(writes == 0);
    runConnectionDisplay(1000, online);
    CHECK(writes == 2 && !enabled);
    for (uint32_t now = 1001; now <= 1066; ++now) {
        const unsigned before = writes;
        runConnectionDisplay(now, online);
        CHECK(writes == before + 1);
    }
    CHECK(enabled && windows == 1 && received == active);
    const unsigned unchangedWrites = writes;
    runConnectionDisplay(1067, online);
    CHECK(writes == unchangedWrites);

    runConnectionDisplay(1068, offline);
    failData = true;
    runConnectionDisplay(1069, offline);
    CHECK(windows == 2 && written == 0);
    failData = false;
    runConnectionDisplay(2000, offline);
    CHECK(!enabled);
    for (uint32_t now = 2001; now <= 2066; ++now) {
        runConnectionDisplay(now, offline);
    }
    CHECK(enabled && windows == 3 && received == inactive);

    if (argc == 2) {
        std::ofstream preview(argv[1], std::ios::binary);
        preview.write(reinterpret_cast<const char*>(active.data()), active.size());
        preview.write(reinterpret_cast<const char*>(inactive.data()), inactive.size());
        CHECK(preview);
    }
}

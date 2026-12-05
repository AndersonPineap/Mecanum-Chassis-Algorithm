#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace chassis {

constexpr std::size_t oledDataCapacity = 28;
constexpr char oledHexDigits[] = "0123456789ABCDEF";

struct OledDebugData {
    std::array<char, oledDataCapacity> bytes{};
    std::uint8_t size = 0;
    bool truncated = false;

    void append(char value)
    {
        if (size < bytes.size()) {
            bytes[size++] = value;
        } else {
            truncated = true;
        }
    }

    std::string_view view() const { return {bytes.data(), size}; }
};

// D,<truncated>,<hex> keeps binary data out of the line protocol and fits a 63-byte line.
using OledDebugFrame = std::array<char, 4 + 2 * oledDataCapacity + 1>;

inline std::size_t encodeOledDebugData(OledDebugFrame& frame, const OledDebugData& data)
{
    frame[0] = 'D';
    frame[1] = ',';
    frame[2] = data.truncated ? '1' : '0';
    frame[3] = ',';
    std::size_t offset = 4;
    for (const unsigned char byte : data.view()) {
        frame[offset++] = oledHexDigits[byte >> 4];
        frame[offset++] = oledHexDigits[byte & 0x0f];
    }
    frame[offset++] = '\n';
    return offset;
}

inline bool parseOledDebugData(std::string_view line, OledDebugData& data)
{
    if (line.size() < 6 || line.size() >= OledDebugFrame{}.size() || line.size() % 2 != 0
        || line.substr(0, 2) != "D," || (line[2] != '0' && line[2] != '1') || line[3] != ',') {
        return false;
    }
    OledDebugData decoded{};
    decoded.truncated = line[2] == '1';
    constexpr std::string_view digits = oledHexDigits;
    for (std::size_t offset = 4; offset < line.size(); offset += 2) {
        const auto high = digits.find(line[offset]);
        const auto low = digits.find(line[offset + 1]);
        if (high == digits.npos || low == digits.npos) {
            return false;
        }
        decoded.append(static_cast<char>((high << 4) | low));
    }
    data = decoded;
    return true;
}

} // namespace chassis

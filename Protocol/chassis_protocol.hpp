#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <string_view>

namespace chassis {

constexpr int dutyLimit = 20;
constexpr uint32_t jogTimeoutMs = 350;
constexpr uint32_t wirelessHeartbeatMs = 500;
constexpr uint32_t wirelessHeartbeatTimeoutMs = 3 * wirelessHeartbeatMs;

struct WirelessStatus {
    bool bleConnected = false;
    bool wifiConnected = false;
};

inline std::array<char, 6> wirelessStatusFrame(WirelessStatus status)
{
    return {'W', ',', status.bleConnected ? '1' : '0', ',',
            status.wifiConnected ? '1' : '0', '\n'};
}

inline bool parseWirelessStatus(std::string_view line, WirelessStatus& status)
{
    if (line.size() != 5 || line.substr(0, 2) != "W," || line[3] != ','
        || (line[2] != '0' && line[2] != '1')
        || (line[4] != '0' && line[4] != '1')) {
        return false;
    }
    status = {line[2] == '1', line[4] == '1'};
    return true;
}

class LineBuffer {
public:
    template<class Callback>
    void feed(const void* bytes, std::size_t size, Callback onLine)
    {
        const auto* data = static_cast<const char*>(bytes);
        for (std::size_t i = 0; i < size; ++i) {
            const char byte = data[i];
            if (byte == '\n') {
                if (!discard_) {
                    if (used_ && line_[used_ - 1] == '\r') {
                        --used_;
                    }
                    if (used_) {
                        onLine(std::string_view(line_.data(), used_));
                    }
                }
                used_ = 0;
                discard_ = false;
            } else if (used_ == line_.size() || byte == '\0') {
                discard_ = true;
            } else if (!discard_) {
                line_[used_++] = byte;
            }
        }
    }

    void reset() { used_ = 0; discard_ = false; }
    void discardLine() { discard_ = true; }

private:
    std::array<char, 63> line_{};
    std::size_t used_ = 0;
    bool discard_ = false;
};

template<class Integer>
bool parseInteger(std::string_view text, Integer& value)
{
    if (text.empty()) {
        return false;
    }
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

struct Jog {
    char direction = 'S';
    int duty = 0;
};

inline bool parseJog(std::string_view line, Jog& jog)
{
    if (line.size() < 5 || line.substr(0, 2) != "J," || line[3] != ','
        || !parseInteger(line.substr(4), jog.duty)) {
        return false;
    }
    jog.direction = line[2];
    if (jog.direction == 'S') {
        return jog.duty == 0;
    }
    return std::string_view("FBLRQE1234").find(jog.direction) != std::string_view::npos
        && jog.duty > 0 && jog.duty <= dutyLimit;
}

struct Telemetry {
    int standby = 0;
    std::array<int, 4> motors{};
    std::array<int, 3> servos{};
};

inline bool parseTelemetry(std::string_view line, Telemetry& result)
{
    if (line.substr(0, 2) != "S,") {
        return false;
    }
    line.remove_prefix(2);
    int fields[8];
    for (std::size_t i = 0; i < 8; ++i) {
        const auto comma = line.find(',');
        if ((comma == std::string_view::npos) != (i == 7)
            || !parseInteger(line.substr(0, comma), fields[i])) {
            return false;
        }
        if (i < 7) {
            line.remove_prefix(comma + 1);
        }
    }
    if (fields[0] < 0 || fields[0] > 1) {
        return false;
    }
    result.standby = fields[0];
    for (std::size_t i = 0; i < result.motors.size(); ++i) {
        if (fields[i + 1] < -100 || fields[i + 1] > 100) {
            return false;
        }
        result.motors[i] = fields[i + 1];
    }
    for (std::size_t i = 0; i < result.servos.size(); ++i) {
        if (fields[i + 5] < 0 || fields[i + 5] > 20000) {
            return false;
        }
        result.servos[i] = fields[i + 5];
    }
    return true;
}

} // namespace chassis

#pragma once

#include "chassis_protocol.hpp"
#include <cstdint>
#include <limits>
#include <string_view>

namespace wireless {

using chassis::LineBuffer;

struct Ping {
    uint32_t id = 0;
    bool local = false;
};

inline bool parseId(std::string_view text, uint32_t max, uint32_t& id)
{
    return chassis::parseInteger(text, id) && id <= max;
}

inline bool parsePing(std::string_view line, Ping& ping)
{
    constexpr std::string_view prefix = "PING,";
    constexpr std::string_view localSuffix = ",ESP";
    if (line.substr(0, prefix.size()) != prefix) {
        return false;
    }
    line.remove_prefix(prefix.size());
    ping.local = line.size() >= localSuffix.size()
              && line.substr(line.size() - localSuffix.size()) == localSuffix;
    if (ping.local) {
        line.remove_suffix(localSuffix.size());
    }
    return line.size() <= 4 && parseId(line, 9999, ping.id);
}

inline bool parseStm32Pong(std::string_view line, uint32_t& id)
{
    constexpr std::string_view prefix = "PONG,";
    constexpr std::string_view suffix = ",STM";
    if (line.size() <= prefix.size() + suffix.size()
        || line.substr(0, prefix.size()) != prefix
        || line.substr(line.size() - suffix.size()) != suffix) {
        return false;
    }
    line.remove_prefix(prefix.size());
    line.remove_suffix(suffix.size());
    return parseId(line, std::numeric_limits<uint32_t>::max(), id);
}

} // namespace wireless

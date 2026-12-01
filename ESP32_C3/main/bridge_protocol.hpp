#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <limits>
#include <string_view>

namespace wireless {

constexpr std::size_t maxLineLength = 63;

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
                reset();
            } else if (used_ == line_.size() || byte == '\0') {
                discard_ = true;
            } else if (!discard_) {
                line_[used_++] = byte;
            }
        }
    }

    void reset()
    {
        used_ = 0;
        discard_ = false;
    }

private:
    std::array<char, maxLineLength> line_{};
    std::size_t used_ = 0;
    bool discard_ = false;
};

struct Ping {
    uint32_t id = 0;
    bool local = false;
};

inline bool parseId(std::string_view text, uint32_t max, uint32_t& id)
{
    if (text.empty()) {
        return false;
    }
    const char* const end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, id);
    return result.ec == std::errc{} && result.ptr == end && id <= max;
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

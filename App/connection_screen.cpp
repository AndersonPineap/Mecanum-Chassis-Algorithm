#include "connection_screen.hpp"
#include "oled_debug_protocol.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>

extern "C" {
extern const std::uint8_t connection_font[];
extern const std::size_t connection_font_size;
}

namespace chassis {
namespace {

// U8g2 font format: the 23-byte header precedes the byte and Unicode glyph tables.
// https://github.com/olikraus/u8g2/wiki/u8g2fontformat
constexpr std::size_t fontHeaderSize = 23;
constexpr std::size_t unicodeOffsetField = 21;
constexpr std::size_t zeroRunBits = 2;
constexpr std::size_t oneRunBits = 3;
constexpr std::size_t widthBits = 4;
constexpr std::size_t heightBits = 5;
constexpr std::size_t xOffsetBits = 6;
constexpr std::size_t yOffsetBits = 7;
constexpr std::size_t advanceBits = 8;

unsigned bigEndianWord(const std::uint8_t* bytes)
{
    return (static_cast<unsigned>(bytes[0]) << 8) | bytes[1];
}

struct Glyph {
    const std::uint8_t* data;
    std::size_t size;
};

Glyph findGlyph(char32_t character)
{
    const bool unicode = character > 0xff;
    const std::size_t codeBytes = unicode ? 2 : 1;
    const std::size_t entryHeader = codeBytes + 1;
    std::size_t position = fontHeaderSize;
    if (unicode) {
        position += bigEndianWord(connection_font + unicodeOffsetField);
        if (position + 2 > connection_font_size) {
            return {};
        }
        // The first jump is past the index to the start of the sorted glyph records.
        position += bigEndianWord(connection_font + position);
    }
    while (position + entryHeader <= connection_font_size) {
        const auto* entry = connection_font + position;
        const unsigned code = unicode ? bigEndianWord(entry) : entry[0];
        const std::size_t size = entry[codeBytes];
        if (code == 0 || code > character || size <= entryHeader
            || size > connection_font_size - position) {
            break;
        }
        if (code == character) {
            return {entry + entryHeader, size - entryHeader};
        }
        position += size;
    }
    return {};
}

class GlyphBits {
public:
    explicit GlyphBits(Glyph glyph) : glyph_(glyph) {}

    int read(unsigned width)
    {
        int value = 0;
        for (unsigned bit = 0; bit < width && position_ / 8 < glyph_.size; ++bit, ++position_) {
            value |= ((glyph_.data[position_ / 8] >> (position_ % 8)) & 1) << bit;
        }
        return value;
    }

    int readSigned(unsigned width)
    {
        return read(width) - (1 << (width - 1));
    }

private:
    Glyph glyph_;
    std::size_t position_ = 0;
};

void fillRect(OledFrame& frame, int x, int y, int width, int height)
{
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            setOledPixel(frame, x + column, y + row);
        }
    }
}

int drawGlyph(OledFrame& frame, int x, int baseline, char32_t character, int scale = 1)
{
    const auto glyph = findGlyph(character);
    if (!glyph.data) {
        return 0;
    }
    GlyphBits bits(glyph);
    const int width = bits.read(connection_font[widthBits]);
    const int height = bits.read(connection_font[heightBits]);
    x += scale * bits.readSigned(connection_font[xOffsetBits]);
    const int top = baseline - scale * (height + bits.readSigned(connection_font[yOffsetBits]));
    const int advance = bits.readSigned(connection_font[advanceBits]);
    const int area = width * height;
    for (int position = 0; position < area;) {
        const int blank = bits.read(connection_font[zeroRunBits]);
        const int ink = bits.read(connection_font[oneRunBits]);
        if (blank + ink == 0) {
            break;
        }
        do {
            position += blank;
            for (int end = position + ink; position < end && position < area; ++position) {
                fillRect(frame, x + scale * (position % width), top + scale * (position / width),
                         scale, scale);
            }
        } while (bits.read(1) && position < area);
    }
    return scale * advance;
}

int text(OledFrame& frame, int x, int baseline, const char32_t* string, int scale = 1)
{
    for (; *string; ++string) {
        x += drawGlyph(frame, x, baseline, *string, scale);
    }
    return x;
}

void badge(OledFrame& frame, int x, bool known, bool connected, const char32_t* label)
{
    if (known) {
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; column < 7; ++column) {
                if (connected || row == 0 || row == 6 || column == 0 || column == 6) {
                    setOledPixel(frame, x + column, 4 + row);
                }
            }
        }
    } else {
        text(frame, x, 13, U"?");
    }
    text(frame, x + 9, 13, label);
}

struct Point {
    int x;
    int y;
};

void stroke(OledFrame& frame, Point from, Point to)
{
    const int dx = std::abs(to.x - from.x);
    const int dy = -std::abs(to.y - from.y);
    const int sx = from.x < to.x ? 1 : -1;
    const int sy = from.y < to.y ? 1 : -1;
    int error = dx + dy;
    for (;;) {
        fillRect(frame, from.x - 1, from.y - 1, 3, 3);
        if (from.x == to.x && from.y == to.y) {
            return;
        }
        const int doubled = 2 * error;
        if (doubled >= dy) {
            error += dy;
            from.x += sx;
        }
        if (doubled <= dx) {
            error += dx;
            from.y += sy;
        }
    }
}

void drawDirection(OledFrame& frame, char direction)
{
    constexpr int cx = 64;
    constexpr int cy = 34;
    const auto* label = U"停车";
    if (direction == 'Q' || direction == 'E') {
        constexpr std::array<Point, 10> arc{{{-7,-10}, {-13,-5}, {-14,2}, {-9,11}, {0,14},
                                            {9,11}, {14,2}, {12,-7}, {7,-12}, {0,-13}}};
        const int sign = direction == 'Q' ? 1 : -1;
        const auto at = [sign](Point p) { return Point{cx + sign * p.x, cy + p.y}; };
        for (std::size_t i = 1; i < arc.size(); ++i) {
            stroke(frame, at(arc[i - 1]), at(arc[i]));
        }
        stroke(frame, at(arc.back()), at({7,-14}));
        stroke(frame, at(arc.back()), at({6,-7}));
        label = direction == 'Q' ? U"左旋" : U"右旋";
    } else if (direction >= '1' && direction <= '4') {
        for (int wheel = 0; wheel < 4; ++wheel) {
            const int x = cx - 16 + 20 * (wheel % 2);
            const int y = cy - 13 + 15 * (wheel / 2);
            if (wheel == direction - '1') {
                fillRect(frame, x, y, 12, 11);
            } else {
                fillRect(frame, x, y, 12, 2);
                fillRect(frame, x, y + 9, 12, 2);
                fillRect(frame, x, y + 2, 2, 7);
                fillRect(frame, x + 10, y + 2, 2, 7);
            }
        }
        const char32_t wheelLabel[] = {U'单', U'轮', U' ', static_cast<char32_t>(direction), U'\0'};
        text(frame, 46, 62, wheelLabel);
        return;
    } else if (direction == 'S') {
        fillRect(frame, cx - 10, cy - 10, 21, 21);
    } else {
        const auto at = [direction](Point p) {
            switch (direction) {
            case 'B': return Point{cx - p.x, cy - p.y};
            case 'L': return Point{cx + p.y, cy - p.x};
            case 'R': return Point{cx - p.y, cy + p.x};
            default: return Point{cx + p.x, cy + p.y};
            }
        };
        stroke(frame, at({0,14}), at({0,-14}));
        stroke(frame, at({0,-14}), at({-10,-4}));
        stroke(frame, at({0,-14}), at({10,-4}));
        switch (direction) {
        case 'B': label = U"后退"; break;
        case 'L': label = U"左移"; break;
        case 'R': label = U"右移"; break;
        default: label = U"前进"; break;
        }
    }
    text(frame, 52, 62, label);
}

bool drawData(OledFrame& frame, std::string_view bytes, bool hex)
{
    constexpr int firstBaseline = 27;
    constexpr int rowHeight = 11;
    constexpr int left = 5;
    if (hex) {
        constexpr int bytesPerRow = 7;
        const auto visible = std::min(bytes.size(), oledDataCapacity);
        for (std::size_t i = 0; i < visible; ++i) {
            const auto byte = static_cast<unsigned char>(bytes[i]);
            const int x = left + 17 * (i % bytesPerRow);
            const int baseline = firstBaseline + rowHeight * (i / bytesPerRow);
            const int next = x + drawGlyph(frame, x, baseline, oledHexDigits[byte >> 4]);
            drawGlyph(frame, next, baseline, oledHexDigits[byte & 0x0f]);
        }
        return visible < bytes.size();
    }

    int x = left;
    int baseline = firstBaseline;
    for (const unsigned char byte : bytes) {
        if (byte == '\r') {
            continue;
        }
        if (byte == '\n' || x > oledWidth - 11) {
            x = left;
            baseline += rowHeight;
        }
        if (byte != '\n') {
            if (baseline >= oledHeight) {
                return true;
            }
            x += drawGlyph(frame, x, baseline, byte);
        }
    }
    return false;
}

} // namespace

void renderOledDebugScreen(OledFrame& frame, ConnectionStatus status, OledDebugView debug, uint32_t now)
{
    frame.fill(0);
    fillRect(frame, 5, 16, oledWidth - 10, 1);
    if (debug.direction) {
        text(frame, 5, 13, U"JOG");
        drawDirection(frame, debug.direction);
    } else if (!debug.data.empty()) {
        const bool hex = std::any_of(debug.data.begin(), debug.data.end(), [](unsigned char byte) {
            return (byte < 0x20 || byte > 0x7e) && byte != '\r' && byte != '\n';
        });
        text(frame, 5, 13, debug.source == OledDebugSource::ble ? U"BLE RX" : U"HC-05 RX");
        if (hex) {
            text(frame, 94, 13, U"HEX");
        }
        const bool clipped = drawData(frame, debug.data, hex);
        if (clipped || debug.truncated) {
            text(frame, 117, 13, U"+");
        }
    } else {
        text(frame, 5, 13, U"HC-05");
        if constexpr (oledShowEsp32) {
            badge(frame, 40, status.espOnline, true, U"C3");
            badge(frame, 64, status.espOnline, status.bleConnected, U"BLE");
            badge(frame, 94, status.espOnline, status.wifiConnected, U"WiFi");
        }
        const int dotStart = text(frame, 13, 43, U"Waiting", 2);
        const unsigned dots = (now / 300) % 4;
        for (unsigned dot = 0; dot < dots; ++dot) {
            fillRect(frame, dotStart + 6 * dot, 40, 4, 4);
        }
    }
}

} // namespace chassis

#include "connection_screen.hpp"

#include <cstddef>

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

int drawGlyph(OledFrame& frame, int x, int baseline, char32_t character)
{
    const auto glyph = findGlyph(character);
    if (!glyph.data) {
        return 0;
    }
    GlyphBits bits(glyph);
    const int width = bits.read(connection_font[widthBits]);
    const int height = bits.read(connection_font[heightBits]);
    x += bits.readSigned(connection_font[xOffsetBits]);
    const int top = baseline - height - bits.readSigned(connection_font[yOffsetBits]);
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
                setOledPixel(frame, x + position % width, top + position / width);
            }
        } while (bits.read(1) && position < area);
    }
    return advance;
}

void text(OledFrame& frame, int x, int baseline, const char32_t* string)
{
    for (; *string; ++string) {
        x += drawGlyph(frame, x, baseline, *string);
    }
}

void badge(OledFrame& frame, int x, bool known, bool connected, const char32_t* label)
{
    if (known) {
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; column < 7; ++column) {
                if (connected || row == 0 || row == 6 || column == 0 || column == 6) {
                    setOledPixel(frame, x + column, 54 + row);
                }
            }
        }
    } else {
        text(frame, x, 62, U"?");
    }
    text(frame, x + 11, 62, label);
}

} // namespace

void renderConnectionScreen(OledFrame& frame, ConnectionStatus status)
{
    frame.fill(0);
    text(frame, 5, 13, U"连接指示");
    for (int x = 5; x < oledWidth - 5; ++x) {
        setOledPixel(frame, x, 16);
    }
    const auto* hc05Status = status.hc05Active ? U"有数据" : U"无数据";
    if constexpr (oledShowEsp32) {
        text(frame, 5, 32, U"HC-05");
        text(frame, 87, 32, hc05Status);
        text(frame, 5, 48, U"ESP32-C3");
        text(frame, 99, 48, status.espOnline ? U"在线" : U"离线");
        badge(frame, 5, status.espOnline, status.bleConnected, U"BLE");
        badge(frame, 63, status.espOnline, status.wifiConnected, U"WiFi");
    } else {
        text(frame, 49, 35, U"HC-05");
        text(frame, 46, 53, hc05Status);
    }
}

} // namespace chassis

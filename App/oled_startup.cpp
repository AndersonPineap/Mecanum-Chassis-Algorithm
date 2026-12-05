#include "oled_startup.hpp"

#include <algorithm>

namespace chassis {
namespace {

constexpr std::uint32_t gatherMs = 1000;
constexpr std::uint32_t outlineStartMs = 700;
constexpr std::uint32_t liftMs = 800;
constexpr std::uint32_t firstLetterMs = 1100;
constexpr std::uint32_t letterIntervalMs = 125;
constexpr std::uint32_t morphStartMs = 2100;
constexpr int fullCoverage = 16;
constexpr int cloudCenterX = oledWidth / 2;
constexpr int cloudBaseY = 44;
constexpr int cloudRise = 11;
constexpr int cloudMiddle = -13;
constexpr int cloudLeft = -25, cloudRight = 25, cloudTop = -26;

struct Point { int x; int y; };

constexpr bool inCircle(int x, int y, int radius)
{
    return x * x + y * y <= radius * radius;
}

constexpr bool cloudBody(int x, int y)
{
    return (x >= -17 && x <= 17 && y >= -16 && y <= 0)
        || inCircle(x + 17, y + 8, 8) || inCircle(x - 17, y + 8, 8)
        || inCircle(x + 6, y + 14, 12) || inCircle(x - 8, y + 14, 10);
}

constexpr bool cloudOutline(int x, int y)
{
    return cloudBody(x, y) && !(cloudBody(x - 2, y) && cloudBody(x + 2, y)
                              && cloudBody(x, y - 2) && cloudBody(x, y + 2));
}

// Sample the same outline that is drawn when the particles finish converging.
constexpr auto particleTargets()
{
    std::array<Point, 48> targets{};
    std::size_t count = 0;
    for (int y = cloudTop; y <= 0; ++y) {
        for (int x = cloudLeft; x <= cloudRight; ++x) {
            count += cloudOutline(x, y);
        }
    }
    std::size_t seen = 0, next = 0;
    for (int y = cloudTop; y <= 0; ++y) {
        for (int x = cloudLeft; x <= cloudRight; ++x) {
            if (cloudOutline(x, y) && seen++ == next * count / targets.size()) {
                targets[next++] = {cloudCenterX + x, cloudBaseY + y};
                if (next == targets.size()) {
                    return targets;
                }
            }
        }
    }
    return targets;
}

constexpr auto targets = particleTargets();
static_assert(targets.back().x > 0);

// Ordered dithering changes the density of lit pixels on the monochrome OLED.
constexpr int bayer[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5},
};

void drawPixel(OledFrame& frame, int x, int y, int coverage)
{
    if (bayer[y & 3][x & 3] < coverage) {
        setOledPixel(frame, x, y);
    }
}

void drawCloud(OledFrame& frame, int baseY, int coverage, int scale = 256)
{
    for (int y = cloudTop; y <= 0; ++y) {
        for (int x = cloudLeft; x <= cloudRight; ++x) {
            if (cloudOutline(x, y)) {
                drawPixel(frame, cloudCenterX + x * scale / 256,
                          baseY + cloudMiddle + (y - cloudMiddle) * scale / 256, coverage);
            }
        }
    }
}

// Fixed-point smoothstep. The endpoints have zero slope.
int ease(int elapsed, int duration)
{
    const int t = std::clamp(elapsed, 0, duration) * 256 / duration;
    return t * t * (768 - 2 * t) / (256 * 256);
}

void drawParticles(OledFrame& frame, int elapsed)
{
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const auto seed = static_cast<std::uint32_t>(i + 1) * 0x9e3779b9u;
        const int inset = 2 + (seed >> 20) % 7;
        const int across = 2 + (seed >> 24) % (oledWidth - 4);
        const int down = 2 + (seed >> 24) % (oledHeight - 4);

        Point start{};
        switch (i % 4) {
        case 0: start = {across, inset}; break;
        case 1: start = {oledWidth - 1 - inset, down}; break;
        case 2: start = {across, oledHeight - 1 - inset}; break;
        default: start = {inset, down}; break;
        }

        const int delay = (seed >> 16) % 215;
        const int arrival = gatherMs - (seed >> 8) % 210;
        const int progress = ease(elapsed - delay, arrival - delay);
        const auto target = targets[i];
        const int arc = progress * (256 - progress) / 256;
        const int x = start.x + (target.x - start.x) * progress / 256
            + (start.y - cloudBaseY) * arc / 256;
        const int y = start.y + (target.y - start.y) * progress / 256
            + (cloudCenterX - start.x) * arc / 256;
        setOledPixel(frame, x, y);
        if (i % 6 == 0 && progress < 192) {
            setOledPixel(frame, x + 1, y);
            setOledPixel(frame, x, y + 1);
        }
    }
}

// Rows of the six 5×7 letters in “Kumori”, drawn at twice their native size.
constexpr std::uint8_t word[][7] = {
    {0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001},
    {0b00000, 0b00000, 0b10001, 0b10001, 0b10001, 0b10011, 0b01101},
    {0b00000, 0b00000, 0b11010, 0b10101, 0b10101, 0b10101, 0b10101},
    {0b00000, 0b00000, 0b01110, 0b10001, 0b10001, 0b10001, 0b01110},
    {0b00000, 0b00000, 0b10110, 0b11001, 0b10000, 0b10000, 0b10000},
    {0b00100, 0b00000, 0b01100, 0b00100, 0b00100, 0b00100, 0b01110},
};

constexpr std::size_t wordLength = sizeof(word) / sizeof(word[0]);
constexpr int letterAdvance = 12;
constexpr int textLeft = (oledWidth - (static_cast<int>(wordLength) * letterAdvance - 2)) / 2;
constexpr int textTop = 46;

void drawWord(OledFrame& frame, std::size_t shown, int coverage)
{
    for (std::size_t letter = 0; letter < shown; ++letter) {
        const int left = textLeft + static_cast<int>(letter) * letterAdvance;
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if (word[letter][row] & (0x10 >> col)) {
                    for (int y = 0; y < 2; ++y) {
                        for (int x = 0; x < 2; ++x) {
                            drawPixel(frame, left + 2 * col + x, textTop + 2 * row + y, coverage);
                        }
                    }
                }
            }
        }
    }
}

void drawSpinner(OledFrame& frame, std::uint32_t spinMs, int coverage)
{
    constexpr std::array<Point, 12> ring{{
        {0, -11}, {6, -10}, {10, -6}, {11, 0}, {10, 6}, {6, 10},
        {0, 11}, {-6, 10}, {-10, 6}, {-11, 0}, {-10, -6}, {-6, -10},
    }};
    constexpr int centerY = cloudBaseY - cloudRise + cloudMiddle;
    const auto head = (spinMs / oledStartupFrameIntervalMs) % ring.size();
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto age = (head + ring.size() - i) % ring.size();
        const int radius = age == 0 ? 2 : age < 4 ? 1 : 0;
        for (int y = -radius; y <= radius; ++y) {
            for (int x = -radius; x <= radius; ++x) {
                if (inCircle(x, y, radius)) {
                    drawPixel(frame, cloudCenterX + ring[i].x + x, centerY + ring[i].y + y,
                              coverage);
                }
            }
        }
    }
}

} // namespace

void renderOledStartupFrame(OledFrame& frame, std::uint32_t elapsedMs)
{
    frame.fill(0);
    if (elapsedMs < gatherMs) {
        drawParticles(frame, static_cast<int>(elapsedMs));
        if (elapsedMs >= outlineStartMs) {
            const int coverage = (elapsedMs - outlineStartMs) * fullCoverage / (gatherMs - outlineStartMs);
            drawCloud(frame, cloudBaseY, coverage);
        }
        return;
    }

    if (elapsedMs >= morphStartMs) {
        const int morph = ease(static_cast<int>(std::min(elapsedMs, oledStartupIntroMs) - morphStartMs),
                              oledStartupIntroMs - morphStartMs);
        const int spinnerCoverage = fullCoverage * morph / 256;
        drawCloud(frame, cloudBaseY - cloudRise, fullCoverage - spinnerCoverage, 256 - morph / 2);
        drawSpinner(frame, 0, spinnerCoverage);
        drawWord(frame, wordLength, fullCoverage);
        return;
    }

    const int rise = cloudRise * ease(elapsedMs - gatherMs, liftMs) / 256;
    drawCloud(frame, cloudBaseY - rise, fullCoverage);
    if (elapsedMs >= firstLetterMs) {
        const auto shown = 1 + (elapsedMs - firstLetterMs) / letterIntervalMs;
        drawWord(frame, std::min(wordLength, static_cast<std::size_t>(shown)), fullCoverage);
    }
}

void renderOledLoadingFrame(OledFrame& frame, std::uint32_t spinMs, std::uint32_t fadeMs)
{
    frame.fill(0);
    if (fadeMs >= oledStartupFadeMs) {
        return;
    }
    const int coverage = fullCoverage * (oledStartupFadeMs - fadeMs) / oledStartupFadeMs;
    drawSpinner(frame, spinMs, coverage);
    drawWord(frame, wordLength, coverage);
}

} // namespace chassis

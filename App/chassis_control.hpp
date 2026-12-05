#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace chassis {

struct Jog;

// All wheel arrays follow left front, right front, left back, right back.
template<class T>
using Wheels = std::array<T, 4>;

struct Motion {
    float forward = 0;
    float left = 0;
    // Wheel-edge contribution of positive CCW rotation, in the same units as forward.
    float turn = 0;
};

Wheels<float> mixWheelTargets(Motion motion, float limit);

class ManualJog {
public:
    bool receive(std::string_view frame, std::uint32_t nowMs);
    void apply(Jog jog, std::uint32_t nowMs);
    void expire(std::uint32_t nowMs);
    void stop();
    const Wheels<int>& duty() const { return duty_; }

private:
    Wheels<int> duty_{};
    std::uint32_t lastMotionMs_ = 0;
    bool active_ = false;
};

enum class CounterWidth { bits16, bits32 };
constexpr std::uint32_t maxEncoderSampleGapMs = 200;

class EncoderReading {
public:
    static std::optional<EncoderReading> measure(std::uint32_t before, std::uint32_t after,
                                                 CounterWidth width, int sign,
                                                 std::uint32_t elapsedMs);
    std::int32_t delta() const { return delta_; }
    std::int32_t countsPerSecond() const;
    std::optional<std::int32_t> rpmTenths(std::uint32_t countsPerWheelTurn) const;

private:
    EncoderReading(std::int32_t delta, std::uint32_t elapsedMs)
        : delta_(delta), elapsedMs_(elapsedMs) {}

    std::int32_t delta_;
    std::uint32_t elapsedMs_;
};

struct PiTuning {
    float kp;
    float ki;
    float outputLimit;
    float integralLimit;
};

class WheelPI {
public:
    float step(float target, float measured, float elapsedSeconds, const PiTuning& tuning);
    void reset() { integral_ = 0; }

private:
    float integral_ = 0;
};

} // namespace chassis

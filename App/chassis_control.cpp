#include "chassis_control.hpp"
#include "chassis_protocol.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace chassis {
namespace {

Wheels<int> jogDuty(Jog jog)
{
    Wheels<int> duty{};
    if (jog.direction >= '1' && jog.direction <= '4') {
        duty[jog.direction - '1'] = jog.duty;
        return duty;
    }

    const float magnitude = static_cast<float>(jog.duty);
    Motion motion{};
    switch (jog.direction) {
    case 'F': motion.forward = magnitude; break;
    case 'B': motion.forward = -magnitude; break;
    case 'L': motion.left = magnitude; break;
    case 'R': motion.left = -magnitude; break;
    case 'Q': motion.turn = magnitude; break;
    case 'E': motion.turn = -magnitude; break;
    }
    const auto wheels = mixWheelTargets(motion, static_cast<float>(dutyLimit));
    for (std::size_t i = 0; i < duty.size(); ++i) {
        duty[i] = static_cast<int>(wheels[i]);
    }
    return duty;
}

std::int32_t clampRate(std::int64_t value)
{
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(
        value, std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max()));
}

} // namespace

Wheels<float> mixWheelTargets(Motion motion, float limit)
{
    if (!std::isfinite(limit) || limit <= 0) {
        return {};
    }
    const auto [forward, left, turn] = motion;
    Wheels<float> wheels{
        forward - left - turn, forward + left + turn,
        forward + left - turn, forward - left + turn,
    };
    float peak = 0;
    for (float speed : wheels) {
        if (!std::isfinite(speed)) {
            return {};
        }
        peak = std::max(peak, std::abs(speed));
    }
    if (peak > limit) {
        for (float& speed : wheels) {
            speed = (speed / peak) * limit;
        }
    }
    return wheels;
}

bool ManualJog::receive(std::string_view frame, std::uint32_t nowMs)
{
    Jog jog;
    if (!parseJog(frame, jog)) {
        return false;
    }
    apply(jog, nowMs);
    return true;
}

void ManualJog::apply(Jog jog, std::uint32_t nowMs)
{
    if (jog.direction == 'S') {
        stop();
    } else {
        duty_ = jogDuty(jog);
        lastMotionMs_ = nowMs;
        active_ = true;
    }
}

void ManualJog::expire(std::uint32_t nowMs)
{
    if (active_ && nowMs - lastMotionMs_ >= jogTimeoutMs) {
        stop();
    }
}

void ManualJog::stop()
{
    duty_ = {};
    active_ = false;
}

std::optional<EncoderReading> EncoderReading::measure(
    std::uint32_t before, std::uint32_t after, CounterWidth width, int sign,
    std::uint32_t elapsedMs)
{
    if (elapsedMs == 0 || elapsedMs > maxEncoderSampleGapMs || (sign != 1 && sign != -1)) {
        return std::nullopt;
    }
    const std::uint64_t modulus = std::uint64_t{1} << (width == CounterWidth::bits16 ? 16 : 32);
    const std::uint32_t wrapped = (after - before) & static_cast<std::uint32_t>(modulus - 1);
    const std::uint64_t half = modulus / 2;
    if (wrapped == half) {
        return std::nullopt; // Exactly half a turn of the counter is direction-ambiguous.
    }
    const auto delta = wrapped < half ? static_cast<std::int64_t>(wrapped)
                                      : static_cast<std::int64_t>(wrapped) - static_cast<std::int64_t>(modulus);
    return EncoderReading(static_cast<std::int32_t>(delta * sign), elapsedMs);
}

std::int32_t EncoderReading::countsPerSecond() const
{
    return clampRate(static_cast<std::int64_t>(delta_) * 1000 / elapsedMs_);
}

std::optional<std::int32_t> EncoderReading::rpmTenths(std::uint32_t countsPerWheelTurn) const
{
    if (countsPerWheelTurn == 0) {
        return std::nullopt;
    }
    const auto denominator = static_cast<std::int64_t>(elapsedMs_) * countsPerWheelTurn;
    return clampRate(static_cast<std::int64_t>(delta_) * 600000 / denominator);
}

float WheelPI::step(float target, float measured, float elapsedSeconds, const PiTuning& tuning)
{
    if (!std::isfinite(target) || !std::isfinite(measured)
        || !std::isfinite(elapsedSeconds) || elapsedSeconds <= 0 || target == 0
        || !std::isfinite(tuning.kp) || tuning.kp < 0
        || !std::isfinite(tuning.ki) || tuning.ki < 0
        || !std::isfinite(tuning.outputLimit) || tuning.outputLimit <= 0
        || !std::isfinite(tuning.integralLimit) || tuning.integralLimit < 0) {
        reset();
        return 0;
    }

    const float error = target - measured;
    const float proportional = tuning.kp * error;
    const float increment = tuning.ki * error * elapsedSeconds;
    if (!std::isfinite(proportional) || !std::isfinite(increment)) {
        reset();
        return 0;
    }

    const float previous = std::clamp(integral_, -tuning.integralLimit, tuning.integralLimit);
    const float candidate = std::clamp(previous + increment, -tuning.integralLimit, tuning.integralLimit);
    // Allow unwinding while saturated. Clamp new accumulation at the output limit.
    if (candidate > previous && proportional + candidate > tuning.outputLimit) {
        integral_ = std::max(previous, tuning.outputLimit - proportional);
    } else if (candidate < previous && proportional + candidate < -tuning.outputLimit) {
        integral_ = std::min(previous, -tuning.outputLimit - proportional);
    } else {
        integral_ = candidate;
    }
    return std::clamp(proportional + integral_, -tuning.outputLimit, tuning.outputLimit);
}

} // namespace chassis

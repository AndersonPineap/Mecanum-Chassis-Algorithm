#include "chassis_control.hpp"
#include "chassis_protocol.hpp"
#include "check.hpp"

#include <cmath>
#include <limits>
#include <string>

namespace {

using chassis::CounterWidth;
using chassis::EncoderReading;
using chassis::Wheels;

bool near(float actual, float expected)
{
    return std::abs(actual - expected) < 0.0001f;
}

void checkMixing()
{
    CHECK(chassis::mixWheelTargets({ 2,  0,  0}, 5) == Wheels<float>{ 2,  2,  2,  2});
    CHECK(chassis::mixWheelTargets({-2,  0,  0}, 5) == Wheels<float>{-2, -2, -2, -2});
    CHECK(chassis::mixWheelTargets({ 0,  2,  0}, 5) == Wheels<float>{-2,  2,  2, -2});
    CHECK(chassis::mixWheelTargets({ 0, -2,  0}, 5) == Wheels<float>{ 2, -2, -2,  2});
    CHECK(chassis::mixWheelTargets({ 0,  0,  2}, 5) == Wheels<float>{-2,  2, -2,  2});
    CHECK(chassis::mixWheelTargets({ 0,  0, -2}, 5) == Wheels<float>{ 2, -2,  2, -2});
    CHECK(chassis::mixWheelTargets({}, 5) == Wheels<float>{});
    CHECK(chassis::mixWheelTargets({1, 1, 1}, 0) == Wheels<float>{});
    CHECK(chassis::mixWheelTargets({std::numeric_limits<float>::infinity(), 0, 0}, 1)
          == Wheels<float>{});

    const auto mixed = chassis::mixWheelTargets({1, 1, 1}, 1);
    CHECK(near(mixed[0], -1.f / 3) && near(mixed[1], 1)
          && near(mixed[2], 1.f / 3) && near(mixed[3], 1.f / 3));
}

void checkJog()
{
    chassis::ManualJog jog;
    CHECK(jog.duty() == Wheels<int>{});
    for (std::size_t i = 0; i < jog.duty().size(); ++i) {
        const std::string frame = std::string("J,") + static_cast<char>('1' + i) + ",7";
        Wheels<int> expected{};
        expected[i] = 7;
        CHECK(jog.receive(frame, 100));
        CHECK(jog.duty() == expected);
    }
    CHECK(jog.receive("J,Q,20", 200));
    CHECK(jog.duty() == Wheels<int>{-20, 20, -20, 20});
    CHECK(jog.receive("J,S,0", 201));
    CHECK(jog.duty() == Wheels<int>{});

    constexpr auto start = std::numeric_limits<std::uint32_t>::max() - 10;
    CHECK(jog.receive("J,R,10", start));
    CHECK(!jog.receive("PING,42", start + 300));
    CHECK(!jog.receive("J,F,21", start + 310));
    CHECK(!jog.receive("J,S,1", start + 320));
    jog.expire(start + chassis::jogTimeoutMs - 1);
    CHECK(jog.duty() == Wheels<int>{10, -10, -10, 10});
    jog.expire(start + chassis::jogTimeoutMs);
    CHECK(jog.duty() == Wheels<int>{});
}

void checkEncoder()
{
    const auto forward16 = EncoderReading::measure(65534, 2, CounterWidth::bits16, 1, 20);
    CHECK(forward16 && forward16->delta() == 4 && forward16->countsPerSecond() == 200);
    const auto backward16 = EncoderReading::measure(2, 65534, CounterWidth::bits16, 1, 20);
    CHECK(backward16 && backward16->delta() == -4 && backward16->countsPerSecond() == -200);
    const auto forward32 = EncoderReading::measure(0xfffffffe, 2, CounterWidth::bits32, 1, 20);
    CHECK(forward32 && forward32->delta() == 4);
    const auto backward32 = EncoderReading::measure(2, 0xfffffffe, CounterWidth::bits32, 1, 20);
    CHECK(backward32 && backward32->delta() == -4);

    const auto flipped = EncoderReading::measure(0, 24, CounterWidth::bits32, -1, 24);
    CHECK(flipped && flipped->countsPerSecond() == -1000 && flipped->rpmTenths(2400) == -250);
    CHECK(!flipped->rpmTenths(0));
    CHECK(EncoderReading::measure(42, 42, CounterWidth::bits32, 1, 20)->countsPerSecond() == 0);
    CHECK(!EncoderReading::measure(0, 32768, CounterWidth::bits16, 1, 20));
    CHECK(!EncoderReading::measure(0, 0x80000000, CounterWidth::bits32, 1, 20));
    CHECK(!EncoderReading::measure(0, 1, CounterWidth::bits16, 1, 0));
    CHECK(!EncoderReading::measure(0, 1, CounterWidth::bits16, 1, chassis::maxEncoderSampleGapMs + 1));
    CHECK(!EncoderReading::measure(0, 1, CounterWidth::bits16, 0, 20));
}

void checkPi()
{
    chassis::WheelPI pi;
    const chassis::PiTuning tuning{1, 1, 20, 20};
    CHECK(near(pi.step(1, 0, 1, tuning), 2));
    CHECK(near(pi.step(1, 0, 1, tuning), 3));
    CHECK(near(pi.step(10, 0, 1, tuning), 20));
    CHECK(near(pi.step(50, 0, 1, tuning), 20));
    CHECK(near(pi.step(10, 15, 1, tuning), 0));
    CHECK(near(pi.step(10, 10, 1, tuning), 5));
    CHECK(pi.step(0, 10, 1, tuning) == 0);
    CHECK(near(pi.step(-1, 0, 1, tuning), -2));
    CHECK(pi.step(-1, 0, 0, tuning) == 0);
    CHECK(near(pi.step(-1, 0, 1, tuning), -2));
    pi.reset();
    CHECK(near(pi.step(1, 1, 1, tuning), 0));
}

} // namespace

int main()
{
    checkMixing();
    checkJog();
    checkEncoder();
    checkPi();
}

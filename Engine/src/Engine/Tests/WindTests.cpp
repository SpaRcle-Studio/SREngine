//
// Created by Monika on 16.12.2026.
//

#include <Engine/Tests/WindTests.h>

#include <Utils/World/WorldWind.h>

#include <Codegen/WindTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult WindTest::Run() {
        SR_TRACY_ZONE;

        if (!TestAdvection()) { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestPeriod())    { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestVelocity())  { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool WindTest::TestAdvection() const {
        SR_UTILS_NS::WindState still;
        SR_UTILS_NS::WindState moved;
        moved.SetTravel(SR_MATH_NS::Vector3<double_t>(120.0, -40.0, 75.0), 10.0);

        for (uint32_t i = 0; i < 64; ++i) {
            const SR_MATH_NS::FVector3 position(static_cast<float_t>(i) * 7.3f, static_cast<float_t>(i) * -3.1f, static_cast<float_t>(i) * 5.7f);
            const float_t expected = still.GetGust(position);
            const float_t gust = moved.GetGust(position + SR_MATH_NS::FVector3(120.f, -40.f, 75.f));

            if (std::abs(gust - expected) > 0.01f) {
                SR_ERROR("WindTest::TestAdvection() : the gust {} did not move with the air, expected {}", gust, expected);
                return false;
            }
        }

        return true;
    }

    bool WindTest::TestPeriod() const {
        SR_UTILS_NS::WindState before;
        SR_UTILS_NS::WindState after;

        const double_t period = static_cast<double_t>(SR_UTILS_NS::WindState::NOISE_PERIOD * before.gustSize);
        before.SetTravel(SR_MATH_NS::Vector3<double_t>(period - 0.01, 0.0, 0.0), 0.0);
        after.SetTravel(SR_MATH_NS::Vector3<double_t>(period + 0.01, 0.0, 0.0), 0.0);

        for (uint32_t i = 0; i < 64; ++i) {
            const SR_MATH_NS::FVector3 position(static_cast<float_t>(i) * 11.9f, 3.f, static_cast<float_t>(i) * -8.3f);
            if (std::abs(before.GetGust(position) - after.GetGust(position)) > 0.01f) {
                SR_ERROR("WindTest::TestPeriod() : the gusts jump when the travel passes the period of the noise");
                return false;
            }
        }

        return true;
    }

    bool WindTest::TestVelocity() const {
        SR_UTILS_NS::WindState state;
        state.direction = SR_MATH_NS::FVector3(1.f, 0.5f, 0.f).Normalized();
        state.speed = 8.f;

        const SR_MATH_NS::FVector3 up = SR_MATH_NS::FVector3::Up();

        float_t average = 0.f;
        constexpr uint32_t count = 4096;
        for (uint32_t i = 0; i < count; ++i) {
            const SR_MATH_NS::FVector3 position(static_cast<float_t>(i % 64) * 23.7f, 0.f, static_cast<float_t>(i / 64) * 19.3f);
            const SR_MATH_NS::FVector3 velocity = state.GetVelocity(position, up);

            if (std::abs(velocity.Dot(up)) > 0.001f || velocity.x <= 0.f) {
                SR_ERROR("WindTest::TestVelocity() : the wind does not blow along the surface");
                return false;
            }
            average += velocity.Length() / static_cast<float_t>(count);
        }

        if (std::abs(average - state.speed) > 1.f) {
            SR_ERROR("WindTest::TestVelocity() : the average speed is {}, expected {}", average, state.speed);
            return false;
        }

        state.speed = 0.f;
        if (state.GetVelocity(SR_MATH_NS::FVector3(), up).Length() > 0.f || state.GetForce() > 0.f) {
            SR_ERROR("WindTest::TestVelocity() : calm air moves");
            return false;
        }

        return true;
    }
}

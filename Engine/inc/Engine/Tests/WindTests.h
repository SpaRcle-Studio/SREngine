//
// Created by Monika on 16.12.2026.
//

#ifndef SR_ENGINE_TESTS_WIND_TESTS_H
#define SR_ENGINE_TESTS_WIND_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    /// Поле порывов WindState: едет вместе с воздухом, не рвётся на границе периода, в среднем даёт заданную скорость.
    class WindTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestAdvection() const;
        SR_NODISCARD bool TestPeriod() const;
        SR_NODISCARD bool TestVelocity() const;

    };
}

#endif //SR_ENGINE_TESTS_WIND_TESTS_H

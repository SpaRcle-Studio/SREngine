//
// Created by Monika on 17.12.2026.
//

#ifndef SR_ENGINE_TESTS_VALUE_HOLDER_TESTS_H
#define SR_ENGINE_TESTS_VALUE_HOLDER_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    class OptionalTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    };

    class PairTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    };

    class RawPointerHolderTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestCopy() const;
        SR_NODISCARD bool TestOwnership() const;

    };
}

#endif //SR_ENGINE_TESTS_VALUE_HOLDER_TESTS_H

//
// Created by Monika on 17.12.2026.
//

#ifndef SR_ENGINE_TESTS_STRING_TESTS_H
#define SR_ENGINE_TESTS_STRING_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    class StringTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestComparison() const;
        SR_NODISCARD bool TestFind() const;
        SR_NODISCARD bool TestModification() const;
        SR_NODISCARD bool TestOwnDataArguments() const;
        SR_NODISCARD bool TestStringView() const;
        SR_NODISCARD bool TestHash() const;
        SR_NODISCARD bool TestPathHash() const;
        SR_NODISCARD bool TestCodeUnitString() const;
        SR_NODISCARD bool TestToString() const;

    };

    class LexicalCastTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestIntegers() const;
        SR_NODISCARD bool TestFloatingPoint() const;
        SR_NODISCARD bool TestViewBounds() const;

    };
}

#endif //SR_ENGINE_TESTS_STRING_TESTS_H

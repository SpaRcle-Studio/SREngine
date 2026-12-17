//
// Created by Monika on 17.12.2026.
//

#ifndef SR_ENGINE_TESTS_VECTOR_TESTS_H
#define SR_ENGINE_TESTS_VECTOR_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    class VectorTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestCopyAndMove() const;
        SR_NODISCARD bool TestInsert() const;
        SR_NODISCARD bool TestInsertOtherType() const;
        SR_NODISCARD bool TestErase() const;
        SR_NODISCARD bool TestOwnElementArguments() const;
        SR_NODISCARD bool TestLifetime() const;
        SR_NODISCARD bool TestAllocator() const;
        SR_NODISCARD bool TestGrowth() const;

    };

    class FlatHashMapTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestMap() const;
        SR_NODISCARD bool TestSet() const;

    };

    class QueueTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestOrder() const;
        SR_NODISCARD bool TestErase() const;
        SR_NODISCARD bool TestMove() const;
        SR_NODISCARD bool TestLifetime() const;

    };

    class BitsetTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    };
}

#endif //SR_ENGINE_TESTS_VECTOR_TESTS_H

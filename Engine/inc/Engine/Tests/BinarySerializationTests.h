//
// Created by Monika on 03.12.2026.
//

#ifndef SR_ENGINE_CORE_BINARY_SERIALIZATION_TESTS_H
#define SR_ENGINE_CORE_BINARY_SERIALIZATION_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Tests/TestManager.h>
#include <Utils/Serialization/BinarySerialization.h>

namespace SR_CORE_NS::Tests {
    class BinarySerializationTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        void WriteSample(SR_UTILS_NS::BinarySerializer& serializer) const;
        SR_NODISCARD bool CheckSample(SR_UTILS_NS::BinaryDeserializer& deserializer) const;

        SR_NODISCARD bool TestRoundTrip() const;
        SR_NODISCARD bool TestCorruptedData() const;

    };
}

#endif //SR_ENGINE_CORE_BINARY_SERIALIZATION_TESTS_H

//
// Created by Monika on 03.12.2026.
//

#include <Engine/Tests/BinarySerializationTests.h>

#include <Codegen/BinarySerializationTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    static constexpr uint32_t BINARY_TEST_ITEMS_COUNT = 3;

    SR_UTILS_NS::TestExecutionResult BinarySerializationTest::Run() {
        SR_TRACY_ZONE;

        if (!TestRoundTrip()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestCorruptedData()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    void BinarySerializationTest::WriteSample(SR_UTILS_NS::BinarySerializer& serializer) const {
        serializer.WriteString("hello", SR_UTILS_NS::SerializationId::Create("text"));
        serializer.WriteString("", SR_UTILS_NS::SerializationId::Create("empty"));
        serializer.WriteBool(true, SR_UTILS_NS::SerializationId::Create("flag"));
        serializer.WriteInt(static_cast<int64_t>(-123456789012), SR_UTILS_NS::SerializationId::Create("negative"));
        serializer.WriteUInt(static_cast<uint32_t>(4000000000u), SR_UTILS_NS::SerializationId::Create("unsigned"));
        serializer.WriteFloat(3.25f, SR_UTILS_NS::SerializationId::Create("float"));
        serializer.WriteDouble(-1.0e300, SR_UTILS_NS::SerializationId::Create("double"));

        serializer.BeginObject(SR_UTILS_NS::SerializationId::Create("object"));
        serializer.WriteInt(static_cast<int32_t>(7), SR_UTILS_NS::SerializationId::Create("inner"));
        serializer.EndObject();

        serializer.BeginArray(BINARY_TEST_ITEMS_COUNT, SR_UTILS_NS::SerializationId::Create("array"));
        for (uint32_t i = 0; i < BINARY_TEST_ITEMS_COUNT; ++i) {
            serializer.BeginItem(SR_UTILS_NS::SerializationId::Create("i"));
            serializer.WriteInt(static_cast<int32_t>(i * 10), SR_UTILS_NS::SerializationId::Create("value"));
            serializer.EndItem();
        }
        serializer.EndArray();
    }

    bool BinarySerializationTest::CheckSample(SR_UTILS_NS::BinaryDeserializer& deserializer) const {
        SR_UTILS_NS::String text;
        SR_UTILS_NS::String empty = "not empty";
        bool flag = false;
        int64_t negative = 0;
        uint32_t unsignedValue = 0;
        float_t floatValue = 0.f;
        double_t doubleValue = 0.0;

        deserializer.ReadString(text, SR_UTILS_NS::SerializationId::Create("text"));
        deserializer.ReadString(empty, SR_UTILS_NS::SerializationId::Create("empty"));
        deserializer.ReadBool(flag, SR_UTILS_NS::SerializationId::Create("flag"));
        deserializer.ReadInt(negative, SR_UTILS_NS::SerializationId::Create("negative"));
        deserializer.ReadUInt(unsignedValue, SR_UTILS_NS::SerializationId::Create("unsigned"));
        deserializer.ReadFloat(floatValue, SR_UTILS_NS::SerializationId::Create("float"));
        deserializer.ReadDouble(doubleValue, SR_UTILS_NS::SerializationId::Create("double"));

        if (text != "hello" || !empty.empty() || !flag || negative != -123456789012 || unsignedValue != 4000000000u ||
            !SR_EQUALS(floatValue, 3.25f) || !SR_EQUALS(doubleValue, -1.0e300)
        ) {
            SR_ERROR("BinarySerializationTest::CheckSample() : values are not restored!");
            return false;
        }

        int32_t inner = 0;
        if (!deserializer.BeginObject(SR_UTILS_NS::SerializationId::Create("object"))) {
            SR_ERROR("BinarySerializationTest::CheckSample() : the object is not found!");
            return false;
        }
        deserializer.ReadInt(inner, SR_UTILS_NS::SerializationId::Create("inner"));
        deserializer.EndObject();

        if (inner != 7) {
            SR_ERROR("BinarySerializationTest::CheckSample() : the nested value is not restored!");
            return false;
        }

        if (deserializer.BeginArray(SR_UTILS_NS::SerializationId::Create("array")) != BINARY_TEST_ITEMS_COUNT) {
            SR_ERROR("BinarySerializationTest::CheckSample() : wrong array size!");
            return false;
        }

        for (uint32_t i = 0; i < BINARY_TEST_ITEMS_COUNT; ++i) {
            int32_t value = -1;
            if (!deserializer.BeginItem(SR_UTILS_NS::SerializationId::Create("i"), i)) {
                SR_ERROR("BinarySerializationTest::CheckSample() : array item {} is not found!", i);
                return false;
            }
            deserializer.ReadInt(value, SR_UTILS_NS::SerializationId::Create("value"));
            deserializer.EndItem();

            if (value != static_cast<int32_t>(i * 10)) {
                SR_ERROR("BinarySerializationTest::CheckSample() : array item {} is not restored!", i);
                return false;
            }
        }

        deserializer.EndArray();

        return true;
    }

    bool BinarySerializationTest::TestRoundTrip() const {
        SR_UTILS_NS::BinarySerializer serializer;
        WriteSample(serializer);

        SR_UTILS_NS::Vector<uint8_t> bytes;
        serializer.ToBytes(bytes);

        SR_UTILS_NS::BinaryDeserializer fromBytes;
        if (!fromBytes.LoadFromBytes(bytes.data(), bytes.size()) || !CheckSample(fromBytes)) {
            SR_ERROR("BinarySerializationTest::TestRoundTrip() : failed to restore from bytes!");
            return false;
        }

        /// Через строку проходит SaveToFile: данные двоичные, нули внутри не должны обрезаться
        SR_UTILS_NS::BinaryDeserializer fromString;
        if (!fromString.LoadFromString(serializer.ToString()) || !CheckSample(fromString)) {
            SR_ERROR("BinarySerializationTest::TestRoundTrip() : failed to restore from string!");
            return false;
        }

        return true;
    }

    bool BinarySerializationTest::TestCorruptedData() const {
        SR_UTILS_NS::BinarySerializer serializer;
        WriteSample(serializer);

        SR_UTILS_NS::Vector<uint8_t> bytes;
        serializer.ToBytes(bytes);

        for (SR_UTILS_NS::SizeType size = 0; size < bytes.size(); ++size) {
            SR_UTILS_NS::BinaryDeserializer deserializer;
            if (deserializer.LoadFromBytes(bytes.data(), size)) {
                SR_ERROR("BinarySerializationTest::TestCorruptedData() : truncated data of {} bytes is accepted!", size);
                return false;
            }
        }

        bytes.emplace_back(0);
        {
            SR_UTILS_NS::BinaryDeserializer deserializer;
            if (deserializer.LoadFromBytes(bytes.data(), bytes.size())) {
                SR_ERROR("BinarySerializationTest::TestCorruptedData() : trailing data is accepted!");
                return false;
            }
        }

        constexpr uint8_t rootType = static_cast<uint8_t>(SR_UTILS_NS::SerializationDataType::Root);
        constexpr uint8_t objectType = static_cast<uint8_t>(SR_UTILS_NS::SerializationDataType::Object);

        /// Корень без имени с заявленными миллиардами детей
        const std::array<uint8_t, 10> hugeCount = { 'S', 'R', 'B', 1, rootType, 0, 0xFF, 0xFF, 0xFF, 0x0F };
        {
            SR_UTILS_NS::BinaryDeserializer deserializer;
            if (deserializer.LoadFromBytes(hugeCount.data(), hugeCount.size())) {
                SR_ERROR("BinarySerializationTest::TestCorruptedData() : a huge children count is accepted!");
                return false;
            }
        }

        /// Вложенность глубже предела не должна переполнять стек
        SR_UTILS_NS::Vector<uint8_t> deep = { 'S', 'R', 'B', 1, rootType, 0, 1 };
        constexpr uint32_t depth = 10000;
        for (uint32_t i = 0; i < depth; ++i) {
            deep.emplace_back(objectType);
            deep.emplace_back(0);
            deep.emplace_back(i + 1 == depth ? 0 : 1);
        }
        {
            SR_UTILS_NS::BinaryDeserializer deserializer;
            if (deserializer.LoadFromBytes(deep.data(), deep.size())) {
                SR_ERROR("BinarySerializationTest::TestCorruptedData() : too deep nesting is accepted!");
                return false;
            }
        }

        return true;
    }
}

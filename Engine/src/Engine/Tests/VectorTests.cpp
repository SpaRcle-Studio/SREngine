//
// Created by Monika on 17.12.2026.
//

#include <Engine/Tests/VectorTests.h>
#include <Engine/Tests/LifetimeProbe.h>

#include <Utils/Memory/Allocator.h>
#include <Utils/Types/Bitset.h>
#include <Utils/Types/Queue.h>

#include <Codegen/VectorTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult VectorTest::Run() {
        SR_TRACY_ZONE;

        SR_UTILS_NS::Vector<int32_t>::ValidateErasedLayout();

        if (!TestCopyAndMove())         { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestInsert())              { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestInsertOtherType())     { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestErase())               { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestOwnElementArguments()) { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestLifetime())            { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestAllocator())           { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestGrowth())              { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool VectorTest::TestCopyAndMove() const {
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> source = { "a", "b", "c" };
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> copy = source;
        copy[0] = "changed";

        if (source[0] != "a" || copy.size() != 3 || copy[2] != "c") {
            SR_ERROR("VectorTest::TestCopyAndMove() : the copy is not independent!");
            return false;
        }

        SR_UTILS_NS::Vector<SR_UTILS_NS::String> moved = std::move(copy);
        if (!copy.empty() || moved.size() != 3 || moved[0] != "changed") {
            SR_ERROR("VectorTest::TestCopyAndMove() : wrong result of a move!");
            return false;
        }

        moved = source;
        if (moved != source) {
            SR_ERROR("VectorTest::TestCopyAndMove() : wrong result of a copy assignment!");
            return false;
        }

        moved = { "x" };
        if (moved.size() != 1 || moved[0] != "x") {
            SR_ERROR("VectorTest::TestCopyAndMove() : wrong result of an initializer list assignment!");
            return false;
        }

        return true;
    }

    bool VectorTest::TestInsert() const {
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> strings = { "a", "d" };
        const SR_UTILS_NS::Vector<SR_UTILS_NS::String> middle = { "b", "c" };

        strings.insert(strings.begin() + 1, middle.begin(), middle.end());
        strings.insert(strings.end(), "e");
        strings.insert(strings.begin(), static_cast<size_t>(2), SR_UTILS_NS::String("0"));

        if (strings != SR_UTILS_NS::Vector<SR_UTILS_NS::String>({ "0", "0", "a", "b", "c", "d", "e" })) {
            SR_ERROR("VectorTest::TestInsert() : wrong content after insert: {}", strings);
            return false;
        }

        SR_UTILS_NS::Vector<int32_t> numbers = { 1, 5 };
        numbers.insert(numbers.begin() + 1, static_cast<size_t>(3), 3);
        if (numbers != SR_UTILS_NS::Vector<int32_t>({ 1, 3, 3, 3, 5 })) {
            SR_ERROR("VectorTest::TestInsert() : wrong content after insert of equal values: {}", numbers);
            return false;
        }

        return true;
    }

    bool VectorTest::TestInsertOtherType() const {
        SR_UTILS_NS::Vector<double_t> doubles = { 1.0 };
        doubles.insert(doubles.begin(), 5);
        doubles.insert(doubles.end(), static_cast<size_t>(1), 7);
        if (!SR_EQUALS(doubles[0], 5.0) || !SR_EQUALS(doubles[1], 1.0) || !SR_EQUALS(doubles[2], 7.0)) {
            SR_ERROR("VectorTest::TestInsertOtherType() : the value must be converted: {}", doubles);
            return false;
        }

        const SR_UTILS_NS::Vector<uint8_t> bytes = { 1, 2, 3 };
        SR_UTILS_NS::Vector<uint64_t> wide;
        wide.insert(wide.end(), bytes.begin(), bytes.end());
        if (wide != SR_UTILS_NS::Vector<uint64_t>({ 1, 2, 3 })) {
            SR_ERROR("VectorTest::TestInsertOtherType() : the values of a range must be converted: {}", wide);
            return false;
        }

        return true;
    }

    bool VectorTest::TestErase() const {
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> strings = { "0", "1", "2", "3", "4", "5" };

        auto&& pIt = strings.erase(strings.begin() + 1);
        if (*pIt != "2") {
            SR_ERROR("VectorTest::TestErase() : erase must return the next element!");
            return false;
        }

        strings.erase(strings.begin(), strings.begin() + 2);
        const auto erasedCount = strings.erase_if([](const SR_UTILS_NS::String& value) { return value == "4"; });
        if (erasedCount != 1 || strings != SR_UTILS_NS::Vector<SR_UTILS_NS::String>({ "3", "5" })) {
            SR_ERROR("VectorTest::TestErase() : wrong content after erase: {}", strings);
            return false;
        }

        strings.pop_back();
        strings.shrink_to_fit();
        if (strings.size() != 1 || strings.capacity() != 1 || strings.front() != "3" || strings.index_of("3") != 0 || strings.find("5") != strings.end()) {
            SR_ERROR("VectorTest::TestErase() : wrong content after pop_back: {}", strings);
            return false;
        }

        return true;
    }

    bool VectorTest::TestOwnElementArguments() const {
        SR_UTILS_NS::Vector<SR_UTILS_NS::String> strings = { "first", "second" };

        strings.shrink_to_fit();
        strings.push_back(strings[0]);
        strings.shrink_to_fit();
        strings.emplace_back(strings[1]);
        strings.shrink_to_fit();
        strings.insert(strings.begin(), strings.back());
        strings.shrink_to_fit();
        strings.insert(strings.begin(), static_cast<size_t>(2), strings[1]);
        strings.shrink_to_fit();
        strings.resize(strings.size() + 1, strings[2]);

        if (strings != SR_UTILS_NS::Vector<SR_UTILS_NS::String>({ "first", "first", "second", "first", "second", "first", "second", "second" })) {
            SR_ERROR("VectorTest::TestOwnElementArguments() : wrong content after adding own elements with a reallocation: {}", strings);
            return false;
        }

        strings = { "a", "b", "c" };
        strings.reserve(16);
        strings.insert(strings.begin(), strings[2]);
        if (strings != SR_UTILS_NS::Vector<SR_UTILS_NS::String>({ "c", "a", "b", "c" })) {
            SR_ERROR("VectorTest::TestOwnElementArguments() : wrong content after inserting an own element without a reallocation: {}", strings);
            return false;
        }

        return true;
    }

    bool VectorTest::TestLifetime() const {
        int32_t counter = 0;

        {
            SR_UTILS_NS::Vector<LifetimeProbe> probes;
            for (int32_t i = 0; i < 100; ++i) {
                probes.emplace_back(&counter, i);
            }

            probes.insert(probes.begin() + 50, probes[99]);
            probes.insert(probes.begin(), static_cast<size_t>(3), LifetimeProbe(&counter, 7));
            probes.erase(probes.begin() + 10);
            probes.erase(probes.begin(), probes.begin() + 5);
            probes.erase_if([](const LifetimeProbe& probe) { return probe.GetValue() % 2 == 0; });

            const SR_UTILS_NS::Vector<LifetimeProbe> copy = probes;
            probes = copy;

            for (auto&& probe : probes) {
                if (probe.GetValue() < 0) {
                    SR_ERROR("VectorTest::TestLifetime() : the vector contains a moved-from element!");
                    return false;
                }
            }

            if (counter != static_cast<int32_t>(probes.size() + copy.size())) {
                SR_ERROR("VectorTest::TestLifetime() : {} living instances, expected {}!", counter, probes.size() + copy.size());
                return false;
            }
        }

        if (counter != 0) {
            SR_ERROR("VectorTest::TestLifetime() : {} instances are left after the destruction of the vectors!", counter);
            return false;
        }

        return true;
    }

    bool VectorTest::TestAllocator() const {
        SR_UTILS_NS::MonotonicAllocator allocator(16 * 1024);
        SR_UTILS_NS::Vector<int32_t> numbers(&allocator);
        for (int32_t i = 0; i < 50; ++i) {
            numbers.push_back(i);
        }

        const SR_UTILS_NS::Vector<int32_t> detached = numbers.DetachAllocator();
        if (numbers.GetAllocator() != &allocator || detached.GetAllocator() != nullptr || detached != numbers) {
            SR_ERROR("VectorTest::TestAllocator() : wrong content or allocator of the detached vector!");
            return false;
        }

        return true;
    }

    bool VectorTest::TestGrowth() const {
        constexpr uint32_t count = 1000;
        constexpr uint32_t maxReallocations = 16;

        SR_UTILS_NS::Vector<int32_t> exact;
        exact.resize(count);
        if (exact.capacity() != count) {
            SR_ERROR("VectorTest::TestGrowth() : the first resize must allocate exactly the requested size, capacity is {}!", exact.capacity());
            return false;
        }

        SR_UTILS_NS::Vector<int32_t> resized;
        SR_UTILS_NS::Vector<int32_t> inserted;
        uint32_t resizedReallocations = 0;
        uint32_t insertedReallocations = 0;
        const SR_UTILS_NS::Vector<int32_t> part = { 1, 2, 3 };

        for (uint32_t i = 0; i < count; ++i) {
            const size_t resizedCapacity = resized.capacity();
            resized.resize(resized.size() + 1);
            resizedReallocations += resized.capacity() != resizedCapacity ? 1 : 0;

            const size_t insertedCapacity = inserted.capacity();
            inserted.insert(inserted.end(), part.begin(), part.end());
            insertedReallocations += inserted.capacity() != insertedCapacity ? 1 : 0;
        }

        if (resized.size() != count || resized != SR_UTILS_NS::Vector<int32_t>(count, 0) || inserted.size() != count * part.size() || inserted.back() != 3) {
            SR_ERROR("VectorTest::TestGrowth() : wrong content after a series of increases!");
            return false;
        }

        if (resizedReallocations > maxReallocations || insertedReallocations > maxReallocations) {
            SR_ERROR("VectorTest::TestGrowth() : too many reallocations, resize: {}, insert: {}!", resizedReallocations, insertedReallocations);
            return false;
        }

        return true;
    }

    SR_UTILS_NS::TestExecutionResult FlatHashMapTest::Run() {
        SR_TRACY_ZONE;

        if (!TestMap()) { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestSet()) { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool FlatHashMapTest::TestMap() const {
        SR_HTYPES_NS::FlatHashMap<SR_UTILS_NS::String, uint32_t> map;
        constexpr uint32_t count = 1000;

        for (uint32_t i = 0; i < count; ++i) {
            map[SR_FORMAT("key{}", i)] = i;
        }

        if (map.emplace("key5", 0u).second || map.at("key5") != 5) {
            SR_ERROR("FlatHashMapTest::TestMap() : emplace must not overwrite an existing value!");
            return false;
        }

        for (uint32_t i = 0; i < count; i += 2) {
            if (!map.erase(SR_FORMAT("key{}", i))) {
                SR_ERROR("FlatHashMapTest::TestMap() : erase of an existing key must return true!");
                return false;
            }
        }

        uint32_t iterated = 0;
        for (auto&& [key, value] : map) {
            if (value % 2 == 0 || key != SR_FORMAT("key{}", value)) {
                SR_ERROR("FlatHashMapTest::TestMap() : wrong pair {} - {}!", key, value);
                return false;
            }
            ++iterated;
        }

        if (iterated != count / 2 || map.size() != count / 2 || map.contains("key0") || map.find("key1") == map.end()) {
            SR_ERROR("FlatHashMapTest::TestMap() : wrong content after erase!");
            return false;
        }

        map.clear();
        if (!map.empty() || map.contains("key1")) {
            SR_ERROR("FlatHashMapTest::TestMap() : the map must be empty after clear!");
            return false;
        }

        const SR_HTYPES_NS::FlatHashMap<SR_UTILS_NS::String, uint32_t> initialized = { { "a", 1u }, { "b", 2u }, { "a", 3u } };
        if (initialized.size() != 2 || initialized.at("a") != 1 || initialized.at("b") != 2) {
            SR_ERROR("FlatHashMapTest::TestMap() : wrong content after initialization with a list!");
            return false;
        }

        return true;
    }

    bool FlatHashMapTest::TestSet() const {
        SR_HTYPES_NS::FlatHashSet<uint32_t> set = { 1, 2, 3 };

        if (set.insert(2u).second || !set.insert(4u).second || set.size() != 4) {
            SR_ERROR("FlatHashMapTest::TestSet() : wrong result of insert!");
            return false;
        }
        if (!set.erase(1u) || set.erase(1u) || set.contains(1) || !set.contains(3)) {
            SR_ERROR("FlatHashMapTest::TestSet() : wrong result of erase!");
            return false;
        }

        return true;
    }

    SR_UTILS_NS::TestExecutionResult QueueTest::Run() {
        SR_TRACY_ZONE;

        if (!TestOrder())    { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestErase())    { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestMove())     { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestLifetime()) { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool QueueTest::TestOrder() const {
        SR_UTILS_NS::Queue<uint32_t> queue;
        uint32_t pushed = 0;
        uint32_t popped = 0;

        for (uint32_t step = 0; step < 200; ++step) {
            for (uint32_t i = 0; i < 1 + step % 7; ++i) {
                queue.push_back(pushed++);
            }
            for (uint32_t i = 0; i < step % 6 && !queue.empty(); ++i) {
                if (queue.front() != popped) {
                    SR_ERROR("QueueTest::TestOrder() : expected {}, but got {}!", popped, queue.front());
                    return false;
                }
                queue.pop_front();
                ++popped;
            }

            if (queue.size() != pushed - popped) {
                SR_ERROR("QueueTest::TestOrder() : wrong size {}, expected {}!", queue.size(), pushed - popped);
                return false;
            }
        }

        uint32_t expected = popped;
        for (auto&& value : queue) {
            if (value != expected || queue[expected - popped] != expected) {
                SR_ERROR("QueueTest::TestOrder() : wrong value {} on iteration, expected {}!", value, expected);
                return false;
            }
            ++expected;
        }

        if (expected != pushed) {
            SR_ERROR("QueueTest::TestOrder() : not all the elements were iterated!");
            return false;
        }

        queue.clear();
        queue.push_back(5);
        if (queue.size() != 1 || queue.front() != 5) {
            SR_ERROR("QueueTest::TestOrder() : wrong content after clear!");
            return false;
        }

        return true;
    }

    bool QueueTest::TestErase() const {
        SR_UTILS_NS::Queue<SR_UTILS_NS::String> queue;
        for (auto&& value : { "0", "1", "2", "3", "4", "5" }) {
            queue.emplace_back(value);
        }

        queue.pop_front();

        if (auto&& pNext = queue.erase(queue.begin() + 1); *pNext != "3") {
            SR_ERROR("QueueTest::TestErase() : erase must return the next element, but it is {}!", *pNext);
            return false;
        }
        if (auto&& pNext = queue.erase(queue.begin()); *pNext != "3") {
            SR_ERROR("QueueTest::TestErase() : erase of the front must return the new front, but it is {}!", *pNext);
            return false;
        }
        if (queue.erase(queue.end() - 1) != queue.end()) {
            SR_ERROR("QueueTest::TestErase() : erase of the last element must return the end!");
            return false;
        }

        if (queue.size() != 2 || queue[0] != "3" || queue[1] != "4") {
            SR_ERROR("QueueTest::TestErase() : wrong content after erase!");
            return false;
        }

        return true;
    }

    bool QueueTest::TestMove() const {
        SR_UTILS_NS::Queue<uint32_t> source;
        for (uint32_t i = 0; i < 5; ++i) {
            source.push_back(i);
        }
        source.pop_front();

        const SR_UTILS_NS::Queue<uint32_t> copy = source;
        SR_UTILS_NS::Queue<uint32_t> moved = std::move(source);

        if (!source.empty() || moved.size() != 4 || moved.front() != 1 || copy.size() != 4 || copy.front() != 1) {
            SR_ERROR("QueueTest::TestMove() : wrong result of a copy or a move!");
            return false;
        }

        source.push_back(9);
        moved = std::move(source);
        if (!source.empty() || moved.size() != 1 || moved.front() != 9) {
            SR_ERROR("QueueTest::TestMove() : wrong result of a move assignment!");
            return false;
        }

        return true;
    }

    bool QueueTest::TestLifetime() const {
        int32_t counter = 0;

        {
            SR_UTILS_NS::Queue<LifetimeProbe> queue;
            for (int32_t i = 0; i < 20; ++i) {
                queue.emplace_back(&counter, i);
            }
            for (int32_t i = 0; i < 12; ++i) {
                if (queue.front().GetValue() != i) {
                    SR_ERROR("QueueTest::TestLifetime() : expected {}, but got {}!", i, queue.front().GetValue());
                    return false;
                }
                queue.pop_front();
            }
            queue.erase(queue.begin() + 2);
        }

        if (counter != 0) {
            SR_ERROR("QueueTest::TestLifetime() : {} elements are not destroyed!", counter);
            return false;
        }

        return true;
    }

    SR_UTILS_NS::TestExecutionResult BitsetTest::Run() {
        SR_TRACY_ZONE;

        SR_UTILS_NS::Bitset<70> bits;
        if (bits.Any()) {
            SR_ERROR("BitsetTest::Run() : a new bitset must be empty!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        bits.Set(3);
        bits.Set(69);
        if (!bits.Test(3) || !bits.Test(69) || bits.Test(4) || bits.Test(5) || !bits.Any()) {
            SR_ERROR("BitsetTest::Run() : wrong bits after Set!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        bits.Reset(3);
        bits.Set(69, false);
        if (bits.Any()) {
            SR_ERROR("BitsetTest::Run() : wrong bits after Reset!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        SR_UTILS_NS::Bitset<70> all;
        all.SetAll();
        for (uint32_t i = 0; i < SR_UTILS_NS::Bitset<70>::Size(); ++i) {
            bits.Set(i);
        }
        if (!(bits == all)) {
            SR_ERROR("BitsetTest::Run() : SetAll must be equal to setting every bit!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        all.ResetAll();
        if (all.Any() || bits == all) {
            SR_ERROR("BitsetTest::Run() : wrong bits after ResetAll!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }
}

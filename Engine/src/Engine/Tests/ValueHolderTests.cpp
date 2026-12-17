//
// Created by Monika on 17.12.2026.
//

#include <Engine/Tests/ValueHolderTests.h>
#include <Engine/Tests/LifetimeProbe.h>

#include <Utils/Types/Optional.h>
#include <Utils/Types/Pair.h>
#include <Utils/Types/RawPointerHolder.h>

#include <Codegen/ValueHolderTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    SR_UTILS_NS::TestExecutionResult OptionalTest::Run() {
        SR_TRACY_ZONE;

        SR_UTILS_NS::Optional<SR_UTILS_NS::String> text;
        if (text.has_value() || text || text.value_or("default") != "default") {
            SR_ERROR("OptionalTest::Run() : a new optional must be empty!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        text = "value";
        SR_UTILS_NS::Optional<SR_UTILS_NS::String> copy = text;
        SR_UTILS_NS::Optional<SR_UTILS_NS::String> moved = std::move(text);
        if (!copy || *copy != "value" || !(copy == moved) || moved->size() != 5) {
            SR_ERROR("OptionalTest::Run() : wrong value after a copy or a move!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        copy = SR_UTILS_NS::NullOpt;
        if (copy.has_value() || copy == moved) {
            SR_ERROR("OptionalTest::Run() : the optional must be empty after the assignment of NullOpt!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        int32_t counter = 0;
        {
            SR_UTILS_NS::Optional<LifetimeProbe> probe;
            probe.emplace(&counter, 1);
            probe.emplace(&counter, 2);
            const SR_UTILS_NS::Optional<LifetimeProbe> probeCopy = probe;
            if (counter != 2 || probe->GetValue() != 2) {
                SR_ERROR("OptionalTest::Run() : {} living instances, expected 2!", counter);
                return SR_UTILS_NS::TestExecutionResult::Error;
            }
            probe.reset();
        }
        if (counter != 0) {
            SR_ERROR("OptionalTest::Run() : {} instances are left after the destruction of the optionals!", counter);
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    SR_UTILS_NS::TestExecutionResult PairTest::Run() {
        SR_TRACY_ZONE;

        SR_UTILS_NS::Pair<SR_UTILS_NS::String, int32_t> pair("key", 1);
        SR_UTILS_NS::Pair<SR_UTILS_NS::String, int32_t> copy = pair;
        copy.second = 2;

        auto&& [key, value] = pair;
        if (key != "key" || value != 1 || copy.first != "key" || copy.second != 2) {
            SR_ERROR("PairTest::Run() : the copy is not independent!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        pair = std::move(copy);
        if (pair.first != "key" || pair.second != 2 || !copy.first.empty()) {
            SR_ERROR("PairTest::Run() : wrong result of a move!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        const SR_UTILS_NS::Pair<SR_UTILS_NS::String, int64_t> converted = pair;
        if (converted.first != "key" || converted.second != 2) {
            SR_ERROR("PairTest::Run() : wrong result of a conversion!");
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    SR_UTILS_NS::TestExecutionResult RawPointerHolderTest::Run() {
        SR_TRACY_ZONE;

        if (!TestCopy())      { return SR_UTILS_NS::TestExecutionResult::Error; }
        if (!TestOwnership()) { return SR_UTILS_NS::TestExecutionResult::Error; }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool RawPointerHolderTest::TestCopy() const {
        int32_t counter = 0;

        {
            const SR_UTILS_NS::RawPointerHolder<LifetimeProbe> source(new LifetimeProbe(&counter, 5));
            SR_UTILS_NS::RawPointerHolder<LifetimeProbe> assigned;
            assigned = source;
            const SR_UTILS_NS::RawPointerHolder<LifetimeProbe> constructed = source;

            if (counter != 3 || assigned->GetValue() != 5 || constructed->GetValue() != 5 || assigned == source) {
                SR_ERROR("RawPointerHolderTest::TestCopy() : the copy must own a new object with the same value!");
                return false;
            }

            assigned = SR_UTILS_NS::RawPointerHolder<LifetimeProbe>();
            if (counter != 2 || assigned) {
                SR_ERROR("RawPointerHolderTest::TestCopy() : the assignment of an empty holder must delete the object!");
                return false;
            }

            const SR_UTILS_NS::RawPointerHolder<LifetimeProbe> derived = new DerivedLifetimeProbe(&counter, 7, "derived");
            const SR_UTILS_NS::RawPointerHolder<LifetimeProbe> derivedCopy = derived;
            if (counter != 4 || derivedCopy->GetValue() != 7 || static_cast<const DerivedLifetimeProbe*>(derivedCopy.Get())->GetName() != "derived") {
                SR_ERROR("RawPointerHolderTest::TestCopy() : the copy must keep the type of the object!");
                return false;
            }
        }

        if (counter != 0) {
            SR_ERROR("RawPointerHolderTest::TestCopy() : {} objects are left after the destruction of the holders!", counter);
            return false;
        }

        return true;
    }

    bool RawPointerHolderTest::TestOwnership() const {
        int32_t counter = 0;

        SR_UTILS_NS::RawPointerHolder<LifetimeProbe> holder = nullptr;
        if (holder) {
            SR_ERROR("RawPointerHolderTest::TestOwnership() : the holder created from nullptr must be empty!");
            return false;
        }

        holder = new LifetimeProbe(&counter, 1);
        SR_UTILS_NS::RawPointerHolder<LifetimeProbe> moved = std::move(holder);
        if (holder || !moved || counter != 1) {
            SR_ERROR("RawPointerHolderTest::TestOwnership() : a move must transfer the ownership!");
            return false;
        }

        auto&& pReleased = moved.Release();
        moved.Reset();
        if (moved || counter != 1 || pReleased->GetValue() != 1) {
            SR_ERROR("RawPointerHolderTest::TestOwnership() : Release must not delete the object!");
            return false;
        }

        holder = pReleased;
        holder = nullptr;
        if (holder || counter != 0) {
            SR_ERROR("RawPointerHolderTest::TestOwnership() : the assignment of nullptr must delete the object!");
            return false;
        }

        return true;
    }
}

//
// Created by Monika on 04.12.2026.
//

#ifndef SR_ENGINE_TESTS_ANIMATION_TESTS_H
#define SR_ENGINE_TESTS_ANIMATION_TESTS_H

#include <Engine/stdInclude.h>

#include <Graphics/Animations/AnimationStateMachine.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    class AnimationTestConstantStateRuntime final : public SR_ANIMATIONS_NS::AnimationStateRuntime {
    public:
        void Reset() override;

        SR_NODISCARD float_t GetProgress() const noexcept override;
        SR_NODISCARD float_t GetDuration() const noexcept override { return duration; }
        SR_NODISCARD float_t GetTime() const noexcept override { return time; }

    public:
        float_t duration = 0.f;
        float_t time = 0.f;
        uint64_t lastFrame = SR_UINT64_MAX;

    };

    class AnimationTestConstantState : public SR_ANIMATIONS_NS::AnimationState {
        using Super = SR_ANIMATIONS_NS::AnimationState;
    public:
        AnimationTestConstantState(float_t value, float_t duration);

    public:
        SR_NODISCARD SR_ANIMATIONS_NS::AnimationStateRuntime::Ptr CreateRuntime() const override;
        void Update(SR_ANIMATIONS_NS::UpdateContext& context, SR_ANIMATIONS_NS::AnimationStateRuntime& runtime) const override;

    private:
        float_t m_value = 0.f;
        float_t m_duration = 0.f;

    };

    /// Сэмплинг каналов, условия переходов, crossfade и exit time стейт-машины.
    class AnimationTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestChannelSampling() const;
        SR_NODISCARD bool TestConditions() const;
        SR_NODISCARD bool TestCrossFade() const;
        SR_NODISCARD bool TestExitTime() const;
        SR_NODISCARD bool TestSharedDefinition() const;
        SR_NODISCARD bool TestClipAssetFormat() const;

        SR_NODISCARD static SR_ANIMATIONS_NS::AnimationStateCondition::Ptr CreateBoolCondition(SR_UTILS_NS::StringAtom name, bool value);
        SR_NODISCARD static bool IsPoseTranslation(const SR_ANIMATIONS_NS::AnimationPose& pose, float_t x);
        static void RunStateMachine(const SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime, SR_ANIMATIONS_NS::UpdateContext& context, uint32_t frames);

    };
}

#endif //SR_ENGINE_TESTS_ANIMATION_TESTS_H

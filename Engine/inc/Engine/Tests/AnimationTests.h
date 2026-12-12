//
// Created by Monika on 04.12.2026.
//

#ifndef SR_ENGINE_TESTS_ANIMATION_TESTS_H
#define SR_ENGINE_TESTS_ANIMATION_TESTS_H

#include <Engine/stdInclude.h>

#include <Graphics/Animations/AnimationStateMachine.h>
#include <Graphics/Animations/AnimationGraphInstance.h>
#include <Graphics/Animations/AnimationPoseNode.h>
#include <Graphics/Animations/AnimationBoneMask.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    class AnimationTestConstantStateRuntime final : public SR_ANIMATIONS_NS::AnimationStateRuntime {
    public:
        void Reset() override;
        void SetNormalizedTime(float_t normalizedTime) override { time = normalizedTime * duration; }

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

    class AnimationTestStateRuntime final : public SR_ANIMATIONS_NS::AnimationStateRuntime {
    public:
        void Reset() override;
        void SetNormalizedTime(float_t normalizedTime) override;

        SR_NODISCARD float_t GetProgress() const noexcept override;
        SR_NODISCARD float_t GetDuration() const noexcept override { return duration; }
        SR_NODISCARD float_t GetTime() const noexcept override { return time; }
        SR_NODISCARD bool IsReady() const noexcept override { return isReady; }
        SR_NODISCARD bool HasPose() const noexcept override { return isReady && writesPose; }
        SR_NODISCARD bool IsLooping() const noexcept override { return isLooping; }

    public:
        float_t duration = 0.f;
        float_t time = 0.f;
        uint64_t lastFrame = SR_UINT64_MAX;
        /// Reset флаги не трогает: тест переключает их в рантайме экземпляра
        bool isLooping = true;
        bool isReady = true;
        bool writesPose = true;

    };

    /// Стейт, пишущий value + time * timeScale в translation.x. Без повтора время стоит на длительности,
    /// неготовый стейт не продвигает время и не пишет позу
    class AnimationTestState : public SR_ANIMATIONS_NS::AnimationState {
        using Super = SR_ANIMATIONS_NS::AnimationState;
    public:
        AnimationTestState(float_t value, float_t duration);

    public:
        SR_NODISCARD SR_ANIMATIONS_NS::AnimationStateRuntime::Ptr CreateRuntime() const override;
        void Update(SR_ANIMATIONS_NS::UpdateContext& context, SR_ANIMATIONS_NS::AnimationStateRuntime& runtime) const override;

        void SetTimeScale(float_t timeScale) noexcept { m_timeScale = timeScale; }
        void SetLooping(bool isLooping) noexcept { m_isLooping = isLooping; }
        void SetWritesPose(bool writesPose) noexcept { m_writesPose = writesPose; }

    private:
        float_t m_value = 0.f;
        float_t m_duration = 0.f;
        float_t m_timeScale = 0.f;
        bool m_isLooping = true;
        bool m_writesPose = true;

    };

    class AnimationTestPhaseRuntime final : public SR_ANIMATIONS_NS::AnimationNodeRuntime {
    public:
        float_t phase = 0.f;

    };

    /// Узел позы с собственным циклом длительностью duration в группе синхронизации; пишет нормализованное время в translation.x
    class AnimationTestPhaseNode final : public SR_ANIMATIONS_NS::AnimationPoseNode {
    public:
        AnimationTestPhaseNode(float_t duration, SR_UTILS_NS::StringAtom group);

    public:
        void GetPins(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& inputs, SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& outputs) const override;
        SR_NODISCARD SR_ANIMATIONS_NS::AnimationNodeRuntime::Ptr CreateRuntime() const override;
        void Update(const SR_ANIMATIONS_NS::AnimationNodeContext& context, float_t weight) const override;
        SR_NODISCARD bool Evaluate(const SR_ANIMATIONS_NS::AnimationNodeContext& context, SR_ANIMATIONS_NS::AnimationPose& pose) const override;

    private:
        float_t m_duration = 1.f;
        SR_UTILS_NS::StringAtom m_group;

    };

    /// Узел позы, пишущий value в translation.x всех костей
    class AnimationTestValueNode final : public SR_ANIMATIONS_NS::AnimationPoseNode {
    public:
        explicit AnimationTestValueNode(float_t value);

    public:
        void GetPins(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& inputs, SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& outputs) const override;
        SR_NODISCARD bool Evaluate(const SR_ANIMATIONS_NS::AnimationNodeContext& context, SR_ANIMATIONS_NS::AnimationPose& pose) const override;

    private:
        float_t m_value = 0.f;

    };

    class AnimationTestCountingRuntime final : public SR_ANIMATIONS_NS::AnimationNodeRuntime {
    public:
        void Reset() override { time = 0.f; }

    public:
        float_t time = 0.f;

    };

    /// Узел позы, считающий вызовы Update и Evaluate; пишет value + накопленное время в translation.x всех костей
    class AnimationTestCountingNode final : public SR_ANIMATIONS_NS::AnimationPoseNode {
    public:
        explicit AnimationTestCountingNode(float_t value);

    public:
        void GetPins(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& inputs, SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& outputs) const override;
        SR_NODISCARD SR_ANIMATIONS_NS::AnimationNodeRuntime::Ptr CreateRuntime() const override;
        void Update(const SR_ANIMATIONS_NS::AnimationNodeContext& context, float_t weight) const override;
        SR_NODISCARD bool Evaluate(const SR_ANIMATIONS_NS::AnimationNodeContext& context, SR_ANIMATIONS_NS::AnimationPose& pose) const override;

    public:
        /// в определении, а не в рантайме: рантайм узла вложенного графа тесту недоступен
        mutable uint32_t updateCount = 0;
        mutable uint32_t evaluateCount = 0;
        mutable const AnimationTestCountingRuntime* pLastRuntime = nullptr;

    private:
        float_t m_value = 0.f;

    };

    /// Обновление стейт-машины на позе из одной кости, без скелета; стейты пишут своё значение в translation.x
    class AnimationTestMachine final : public SR_UTILS_NS::NonCopyable {
    public:
        AnimationTestMachine();

    public:
        void Run(const SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime, uint32_t frames);
        /// Один кадр; результат Evaluate машины
        SR_NODISCARD bool RunFrame(const SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime);
        SR_NODISCARD bool IsValue(float_t value) const;
        SR_NODISCARD uint32_t CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType type, SR_UTILS_NS::StringAtom stateName) const;
        /// Индекс первого события, SR_ID_INVALID - нет
        SR_NODISCARD uint32_t FindEvent(SR_ANIMATIONS_NS::AnimationStateEventType type, SR_UTILS_NS::StringAtom stateName) const;

    public:
        SR_ANIMATIONS_NS::AnimationParameterValues parameters;
        SR_ANIMATIONS_NS::AnimationPose referencePose;
        SR_ANIMATIONS_NS::AnimationPose pose;
        SR_ANIMATIONS_NS::AnimationPosePool posePool;
        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationStateEvent> events;
        SR_ANIMATIONS_NS::UpdateContext context;

    };

    /// Сэмплинг каналов, параметры и условия, переходы стейт-машины, форматы ассетов.
    class AnimationTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestChannelSampling() const;
        SR_NODISCARD bool TestConditions() const;
        SR_NODISCARD bool TestParameters() const;
        SR_NODISCARD bool TestTrigger() const;
        SR_NODISCARD bool TestCrossFade() const;
        SR_NODISCARD bool TestFixedDurationAndOffset() const;
        SR_NODISCARD bool TestExitTime() const;
        SR_NODISCARD bool TestAnyState() const;
        SR_NODISCARD bool TestAnyStateInterruption() const;
        SR_NODISCARD bool TestInterruption() const;
        SR_NODISCARD bool TestSubStateMachine() const;
        SR_NODISCARD bool TestRootExit() const;
        SR_NODISCARD bool TestSharedDefinition() const;
        SR_NODISCARD bool TestClipAssetFormat() const;
        SR_NODISCARD bool TestGraphAssetFormat() const;
        SR_NODISCARD bool TestPoseGraph() const;
        SR_NODISCARD bool TestSharedPoseNode() const;
        SR_NODISCARD bool TestPoseGraphSerialization() const;
        SR_NODISCARD bool TestValueNodes() const;
        SR_NODISCARD bool TestBlendByBool() const;
        SR_NODISCARD bool TestBlendByInt() const;
        SR_NODISCARD bool TestInterpTo() const;
        SR_NODISCARD bool TestBlendSpaceWeights() const;
        SR_NODISCARD bool TestSyncGroup() const;
        SR_NODISCARD bool TestBoneMask() const;
        SR_NODISCARD bool TestLayeredBlend() const;
        SR_NODISCARD bool TestAdditive() const;
        SR_NODISCARD bool TestSubGraph() const;
        SR_NODISCARD bool TestGraphState() const;
        SR_NODISCARD bool TestRuleGraph() const;
        SR_NODISCARD bool TestDestinationReset() const;
        SR_NODISCARD bool TestSubStateMachineReentry() const;
        SR_NODISCARD bool TestSubStateMachineExitTime() const;
        SR_NODISCARD bool TestOnceExitTime() const;
        SR_NODISCARD bool TestInterruptionSnapshot() const;
        SR_NODISCARD bool TestSelfTransition() const;
        SR_NODISCARD bool TestBalancedEvents() const;
        SR_NODISCARD bool TestDoubleCrossFade() const;
        SR_NODISCARD bool TestRootExitBlend() const;
        SR_NODISCARD bool TestLoadingDestination() const;
        SR_NODISCARD bool TestSubStateMachineSelfTransition() const;
        SR_NODISCARD bool TestSharedNodeSyncWeight() const;
        SR_NODISCARD bool TestMachineSyncWeight() const;
        SR_NODISCARD bool TestGraphStateReset() const;
        SR_NODISCARD bool TestMachineWithoutPose() const;
        SR_NODISCARD bool TestBlendByIntRetarget() const;
        SR_NODISCARD bool TestRetargetAlignment() const;
        SR_NODISCARD bool TestRetargetTwoBoneIK() const;
        SR_NODISCARD bool TestBlendSpaceOrder() const;
        SR_NODISCARD bool TestScalarWrite() const;
        SR_NODISCARD bool TestSubGraphSharedInput() const;
        SR_NODISCARD bool TestGraphStateLazyEvaluation() const;
        SR_NODISCARD bool TestSlotReplay() const;
        SR_NODISCARD bool TestFailedClip() const;
        SR_NODISCARD bool TestBindingReport() const;
        SR_NODISCARD bool TestKeysPool() const;
        SR_NODISCARD bool TestCurveInterpolation() const;
        SR_NODISCARD bool TestAuthoredClip() const;
        SR_NODISCARD bool TestClipEvents() const;
        SR_NODISCARD bool TestSyncMarkers() const;
        SR_NODISCARD bool TestRootMotion() const;
        SR_NODISCARD bool TestPoseCurves() const;
        SR_NODISCARD bool TestPropertyAccess() const;
        SR_NODISCARD bool TestPropertyBindings() const;
        SR_NODISCARD bool TestAnimatorClipControl() const;

        static uint32_t AddNativeNode(SR_FLUX_NS::FluxGraph& graph, const SR_FLUX_NS::FluxNativeNode::Ptr& pNode);
        static void LinkNodes(SR_FLUX_NS::FluxGraph& graph, uint32_t sourceNode, uint32_t targetNode, uint32_t targetPin);
        SR_NODISCARD static uint32_t FindOutputNode(const SR_FLUX_NS::FluxGraph& graph);

        SR_NODISCARD static uint32_t AddParameterNode(SR_ANIMATIONS_NS::AnimationGraph& graph, SR_UTILS_NS::StringAtom name, SR_ANIMATIONS_NS::AnimationParameterType type);
        SR_NODISCARD static uint32_t AddMathNode(SR_ANIMATIONS_NS::AnimationGraph& graph, SR_UTILS_NS::StringAtom function);
        SR_NODISCARD static uint32_t AddFloatConstant(SR_ANIMATIONS_NS::AnimationGraph& graph, float_t value);
        static void LinkPins(SR_ANIMATIONS_NS::AnimationGraph& graph, uint32_t sourceNode, uint32_t sourcePin, uint32_t targetNode, uint32_t targetPin);

        SR_NODISCARD static SR_ANIMATIONS_NS::AnimationStateMachine::Ptr CreateConstantMachine(SR_UTILS_NS::StringAtom stateName, float_t value);
        SR_NODISCARD static uint32_t AddMachineNode(SR_ANIMATIONS_NS::AnimationGraph& graph, const SR_ANIMATIONS_NS::AnimationStateMachine::Ptr& pMachine);
        /// Обе фазы выхода графа на позе из одной кости, без скелета
        SR_NODISCARD static bool RunPoseGraph(SR_ANIMATIONS_NS::AnimationGraphInstance& instance, const SR_ANIMATIONS_NS::AnimationGraph& graph, AnimationTestMachine& test, uint32_t frames);

        SR_NODISCARD static SR_ANIMATIONS_NS::AnimationParameter MakeParameter(SR_UTILS_NS::StringAtom name, SR_ANIMATIONS_NS::AnimationParameterType type);
        SR_NODISCARD static SR_ANIMATIONS_NS::AnimationStateCondition::Ptr CreateBoolCondition(SR_UTILS_NS::StringAtom name, bool value);
        SR_NODISCARD static SR_ANIMATIONS_NS::AnimationStateCondition::Ptr CreateTriggerCondition(SR_UTILS_NS::StringAtom name);
        SR_NODISCARD static bool IsPoseTranslation(const SR_ANIMATIONS_NS::AnimationPose& pose, float_t x);
        SR_NODISCARD static bool IsBonesTranslation(const SR_ANIMATIONS_NS::AnimationPose& pose, std::span<const float_t> x);
        /// root(0) -> spine(1) -> arm(2) -> hand(3), root(0) -> leg(4)
        static void BuildTestHierarchy(SR_ANIMATIONS_NS::AnimationBoneHierarchy& hierarchy);
        /// Переход без exit time с условием; duration - в долях длительности исходного стейта
        static SR_ANIMATIONS_NS::AnimationStateTransition* AddTransition(SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationState* pFrom, SR_ANIMATIONS_NS::AnimationState* pTo, const SR_ANIMATIONS_NS::AnimationStateCondition::Ptr& pCondition, float_t duration);
        SR_NODISCARD static AnimationTestStateRuntime& GetTestStateRuntime(SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime, const SR_ANIMATIONS_NS::AnimationState* pState);
        SR_NODISCARD static bool CheckFailedClip(AnimationTestMachine& test, SR_UTILS_NS::AssetSlot& clip);
        SR_NODISCARD static SR_ANIMATIONS_NS::AnimationStateMachineRuntime& GetSubMachineRuntime(SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime, const SR_ANIMATIONS_NS::AnimationState* pSubState);

    };
}

#endif //SR_ENGINE_TESTS_ANIMATION_TESTS_H

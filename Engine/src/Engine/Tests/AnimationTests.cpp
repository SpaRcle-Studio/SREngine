//
// Created by Monika on 04.12.2026.
//

#include <Engine/Tests/AnimationTests.h>
#include <Engine/Tests/SceneDirtyTest.h>

#include <Graphics/Animations/AnimationChannel.h>
#include <Graphics/Animations/AnimationPose.h>
#include <Graphics/Animations/AnimationClip.h>
#include <Graphics/Animations/AnimationGraph.h>
#include <Graphics/Animations/AnimationGraphInstance.h>
#include <Graphics/Animations/AnimationPoseNodes.h>
#include <Graphics/Animations/AnimationValueNodes.h>
#include <Graphics/Animations/AnimationBlendSpaceNodes.h>
#include <Graphics/Animations/AnimationLayerNodes.h>
#include <Graphics/Animations/AnimationSubGraph.h>
#include <Graphics/Animations/AnimationSlotNode.h>
#include <Graphics/Animations/AnimationClipPlayback.h>
#include <Graphics/Animations/AnimationProgram.h>
#include <Graphics/Animations/Skeleton.h>
#include <Graphics/Animations/Animator.h>
#include <Graphics/Animations/Retarget/RetargetReferencePoseDeltaAlgorithm.h>
#include <Graphics/Animations/Retarget/RetargetIKCorrection.h>

#include <Utils/Debug.h>
#include <Utils/ECS/GameObject.h>
#include <Utils/ECS/Transform.h>
#include <Utils/World/Scene.h>
#include <Utils/FileSystem/FileSystem.h>
#include <Utils/Serialization/SRASerialization.h>
#include <Utils/TypeTraits/Factory.h>

#include <Codegen/AnimationTests.generated.hpp>

namespace SR_CORE_NS::Tests {
    void AnimationTestConstantStateRuntime::Reset() {
        time = 0.f;
        lastFrame = SR_UINT64_MAX;
    }

    float_t AnimationTestConstantStateRuntime::GetProgress() const noexcept {
        if (duration <= 0.f) {
            return 1.f;
        }
        return time / duration;
    }

    /// ----------------------------------------------------------------------------------------------------------------

    AnimationTestConstantState::AnimationTestConstantState(float_t value, float_t duration)
        : Super()
        , m_value(value)
        , m_duration(duration)
    { }

    SR_ANIMATIONS_NS::AnimationStateRuntime::Ptr AnimationTestConstantState::CreateRuntime() const {
        auto&& pRuntime = new AnimationTestConstantStateRuntime();
        pRuntime->duration = m_duration;
        return SR_ANIMATIONS_NS::AnimationStateRuntime::Ptr(pRuntime);
    }

    void AnimationTestConstantState::Update(SR_ANIMATIONS_NS::UpdateContext& context, SR_ANIMATIONS_NS::AnimationStateRuntime& runtime) const {
        auto&& stateRuntime = static_cast<AnimationTestConstantStateRuntime&>(runtime);

        if (context.pPose) {
            context.pPose->GetTranslations()[0] = SR_MATH_NS::FVector3(m_value, 0.f, 0.f);
        }

        if (stateRuntime.lastFrame == context.frame) {
            return;
        }

        stateRuntime.lastFrame = context.frame;
        stateRuntime.time += context.dt;
        if (stateRuntime.time >= stateRuntime.duration) {
            stateRuntime.time = 0.f;
        }
    }

    /// ----------------------------------------------------------------------------------------------------------------

    AnimationTestPhaseNode::AnimationTestPhaseNode(float_t duration, SR_UTILS_NS::StringAtom group)
        : m_duration(duration)
        , m_group(group)
    { }

    void AnimationTestPhaseNode::GetPins(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& inputs, SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& outputs) const {
        outputs.emplace_back(MakePosePin("Pose"));
    }

    SR_ANIMATIONS_NS::AnimationNodeRuntime::Ptr AnimationTestPhaseNode::CreateRuntime() const {
        return SR_ANIMATIONS_NS::AnimationNodeRuntime::Ptr(new AnimationTestPhaseRuntime());
    }

    void AnimationTestPhaseNode::Update(const SR_ANIMATIONS_NS::AnimationNodeContext& context, float_t weight) const {
        auto&& runtime = context.GetRuntime<AnimationTestPhaseRuntime>();
        runtime.phase = std::fmod(runtime.phase + context.update.dt / m_duration, 1.f);
        context.ProposeSyncLeader(m_group, weight, runtime.phase);
    }

    bool AnimationTestPhaseNode::Evaluate(const SR_ANIMATIONS_NS::AnimationNodeContext& context, SR_ANIMATIONS_NS::AnimationPose& pose) const {
        auto&& runtime = context.GetRuntime<AnimationTestPhaseRuntime>();
        SR_MAYBE_UNUSED const bool isFollower = context.GetSyncLeaderPhase(m_group, runtime.phase);
        pose.GetTranslations()[0] = SR_MATH_NS::FVector3(runtime.phase, 0.f, 0.f);
        return true;
    }

    /// ----------------------------------------------------------------------------------------------------------------

    AnimationTestValueNode::AnimationTestValueNode(float_t value)
        : m_value(value)
    { }

    void AnimationTestValueNode::GetPins(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& inputs, SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& outputs) const {
        outputs.emplace_back(MakePosePin("Pose"));
    }

    bool AnimationTestValueNode::Evaluate(const SR_ANIMATIONS_NS::AnimationNodeContext& context, SR_ANIMATIONS_NS::AnimationPose& pose) const {
        for (auto&& translation : pose.GetTranslations()) {
            translation = SR_MATH_NS::FVector3(m_value, 0.f, 0.f);
        }
        return true;
    }

    /// ----------------------------------------------------------------------------------------------------------------

    void AnimationTestStateRuntime::Reset() {
        time = 0.f;
        lastFrame = SR_UINT64_MAX;
    }

    void AnimationTestStateRuntime::SetNormalizedTime(float_t normalizedTime) {
        time = SR_CLAMP(normalizedTime, 0.f, 1.f) * duration;
    }

    float_t AnimationTestStateRuntime::GetProgress() const noexcept {
        if (duration <= 0.f) {
            return 1.f;
        }
        return time / duration;
    }

    /// ----------------------------------------------------------------------------------------------------------------

    AnimationTestState::AnimationTestState(float_t value, float_t duration)
        : Super()
        , m_value(value)
        , m_duration(duration)
    { }

    SR_ANIMATIONS_NS::AnimationStateRuntime::Ptr AnimationTestState::CreateRuntime() const {
        auto&& pRuntime = new AnimationTestStateRuntime();
        pRuntime->duration = m_duration;
        pRuntime->isLooping = m_isLooping;
        pRuntime->writesPose = m_writesPose;
        return SR_ANIMATIONS_NS::AnimationStateRuntime::Ptr(pRuntime);
    }

    void AnimationTestState::Update(SR_ANIMATIONS_NS::UpdateContext& context, SR_ANIMATIONS_NS::AnimationStateRuntime& runtime) const {
        auto&& stateRuntime = static_cast<AnimationTestStateRuntime&>(runtime);
        if (!stateRuntime.isReady) {
            return;
        }

        if (stateRuntime.lastFrame != context.frame) {
            stateRuntime.lastFrame = context.frame;
            stateRuntime.time += context.dt;

            if (stateRuntime.time >= stateRuntime.duration) {
                stateRuntime.time = stateRuntime.isLooping ? stateRuntime.time - stateRuntime.duration : stateRuntime.duration;
            }
        }

        if (context.pPose && stateRuntime.writesPose) {
            context.pPose->GetTranslations()[0] = SR_MATH_NS::FVector3(m_value + stateRuntime.time * m_timeScale, 0.f, 0.f);
        }
    }

    /// ----------------------------------------------------------------------------------------------------------------

    AnimationTestCountingNode::AnimationTestCountingNode(float_t value)
        : m_value(value)
    { }

    void AnimationTestCountingNode::GetPins(SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& inputs, SR_UTILS_NS::Vector<SR_FLUX_NS::FluxNativePin>& outputs) const {
        outputs.emplace_back(MakePosePin("Pose"));
    }

    SR_ANIMATIONS_NS::AnimationNodeRuntime::Ptr AnimationTestCountingNode::CreateRuntime() const {
        return SR_ANIMATIONS_NS::AnimationNodeRuntime::Ptr(new AnimationTestCountingRuntime());
    }

    void AnimationTestCountingNode::Update(const SR_ANIMATIONS_NS::AnimationNodeContext& context, float_t weight) const {
        auto&& runtime = context.GetRuntime<AnimationTestCountingRuntime>();
        runtime.time += context.update.dt;
        pLastRuntime = &runtime;
        ++updateCount;
    }

    bool AnimationTestCountingNode::Evaluate(const SR_ANIMATIONS_NS::AnimationNodeContext& context, SR_ANIMATIONS_NS::AnimationPose& pose) const {
        auto&& runtime = context.GetRuntime<AnimationTestCountingRuntime>();
        for (auto&& translation : pose.GetTranslations()) {
            translation = SR_MATH_NS::FVector3(m_value + runtime.time, 0.f, 0.f);
        }
        ++evaluateCount;
        return true;
    }

    /// ----------------------------------------------------------------------------------------------------------------

    SR_UTILS_NS::TestExecutionResult AnimationTest::Run() {
        SR_TRACY_ZONE;

        if (!TestChannelSampling()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestConditions()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestParameters()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestTrigger()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestCrossFade()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestFixedDurationAndOffset()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestExitTime()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestAnyState()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestAnyStateInterruption()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestInterruption()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSubStateMachine()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestRootExit()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSharedDefinition()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestClipAssetFormat()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestGraphAssetFormat()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestPoseGraph()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSharedPoseNode()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestPoseGraphSerialization()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestValueNodes()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestBlendByBool()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestBlendByInt()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestInterpTo()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestBlendSpaceWeights()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSyncGroup()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestBoneMask()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestLayeredBlend()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestAdditive()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSubGraph()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestGraphState()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestRuleGraph()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestDestinationReset()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSubStateMachineReentry()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSubStateMachineExitTime()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestOnceExitTime()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestInterruptionSnapshot()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSelfTransition()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestBalancedEvents()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestDoubleCrossFade()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestRootExitBlend()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestLoadingDestination()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSubStateMachineSelfTransition()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSharedNodeSyncWeight()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestMachineSyncWeight()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestGraphStateReset()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestMachineWithoutPose()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestBlendByIntRetarget()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestRetargetAlignment()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestRetargetTwoBoneIK()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestBlendSpaceOrder()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestScalarWrite()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSubGraphSharedInput()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestGraphStateLazyEvaluation()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSlotReplay()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestFailedClip()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestBindingReport()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestKeysPool()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestCurveInterpolation()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestAuthoredClip()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestClipEvents()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSyncMarkers()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestRootMotion()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestPoseCurves()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestPropertyAccess()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestPropertyBindings()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestAnimatorClipControl()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
    }

    bool AnimationTest::TestRuleGraph() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        auto&& pFirst = pMachine->AddState(SRNew<AnimationTestConstantState>(2.f, 1.f));
        auto&& pSecond = pMachine->AddState(SRNew<AnimationTestConstantState>(6.f, 1.f));
        pMachine->AddTransition(pMachine->GetEntryPoint(), pFirst);

        auto&& pTransition = AddTransition(*pMachine, pFirst, pSecond, SR_ANIMATIONS_NS::AnimationStateCondition::Ptr(), 0.f);
        pTransition->CreateRuleGraph();

        auto&& rule = *pTransition->GetRuleGraph();
        uint32_t result = SR_ID_INVALID;
        for (auto&& node : rule.GetNodes()) {
            if (dynamic_cast<const SR_ANIMATIONS_NS::AnimationTransitionResultNode*>(node.GetNative().Get())) {
                result = node.GetId();
            }
        }

        auto&& pParameter = new SR_ANIMATIONS_NS::AnimationGetParameterNode();
        pParameter->SetParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool);
        LinkNodes(rule, AddNativeNode(rule, pParameter), result, 0);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pRuntime = pMachine->CreateRuntime(true);
        test.Run(*pMachine, *pRuntime, 3);

        if (!test.IsValue(2.f)) {
            SR_ERROR("AnimationTest::TestRuleGraph() : transition must wait while its rule graph returns false!");
            return false;
        }

        test.parameters.SetBool("Go", true);
        test.Run(*pMachine, *pRuntime, 1);

        if (!test.IsValue(6.f)) {
            SR_ERROR("AnimationTest::TestRuleGraph() : transition must start when its rule graph returns true!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestDestinationReset() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pFirst = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pSecond = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));

        pMachine->AddTransition(pMachine->GetEntryPoint(), pFirst);
        AddTransition(*pMachine, pFirst, pSecond, CreateBoolCondition("Go", true), 0.f)->SetOffset(0.5f);
        AddTransition(*pMachine, pSecond, pFirst, CreateBoolCondition("Go", false), 0.f);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 3);
        test.parameters.SetBool("Go", true);
        test.Run(*pMachine, *pRuntime, 2);
        test.parameters.SetBool("Go", false);
        test.Run(*pMachine, *pRuntime, 1);

        const float_t firstTime = pRuntime->states[pFirst->GetStateIndex()]->GetTime();
        if (!test.IsValue(0.f) || !SR_EQUALS(firstTime, test.context.dt)) {
            SR_ERROR("AnimationTest::TestDestinationReset() : state entered again must start from the beginning! Time: {}", firstTime);
            return false;
        }

        test.parameters.SetBool("Go", true);
        test.Run(*pMachine, *pRuntime, 1);

        const float_t secondTime = pRuntime->states[pSecond->GetStateIndex()]->GetTime();
        if (!test.IsValue(10.f) || !SR_EQUALS(secondTime, 0.5f + test.context.dt)) {
            SR_ERROR("AnimationTest::TestDestinationReset() : state entered again must start from the transition offset! Time: {}", secondTime);
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSubStateMachineReentry() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSubState = pMachine->AddState(SRNew<SR_ANIMATIONS_NS::AnimationSubStateMachineState>());
        auto&& pAfter = pMachine->AddState(SRNew<AnimationTestConstantState>(2.f, 1.f));
        pMachine->AddTransition(pMachine->GetEntryPoint(), pSubState);
        AddTransition(*pMachine, pSubState, pAfter, SR_ANIMATIONS_NS::AnimationStateCondition::Ptr(), 0.f);
        AddTransition(*pMachine, pAfter, pSubState, CreateBoolCondition("Back", true), 0.f);

        auto&& pSubMachine = pSubState->GetSubMachineMutable();
        auto&& pInner = pSubMachine->AddState(SRNew<AnimationTestConstantState>(1.f, 1.f));
        auto&& pNext = pSubMachine->AddState(SRNew<AnimationTestConstantState>(3.f, 1.f));
        pInner->SetStateName("Inner");
        pSubMachine->AddTransition(pSubMachine->GetEntryPoint(), pInner);
        AddTransition(*pSubMachine, pInner, pNext, CreateBoolCondition("Next", true), 0.f);
        AddTransition(*pSubMachine, pNext, pSubMachine->GetExitState(), CreateBoolCondition("Done", true), 0.f);

        AnimationTestMachine test;
        test.parameters.Build({
            MakeParameter("Back", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("Next", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("Done", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
        });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Next", true);
        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Next", false);
        test.parameters.SetBool("Done", true);
        test.Run(*pMachine, *pRuntime, 2);

        if (!test.IsValue(2.f)) {
            SR_ERROR("AnimationTest::TestSubStateMachineReentry() : nested machine did not exit!");
            return false;
        }

        test.parameters.SetBool("Done", false);
        test.parameters.SetBool("Back", true);
        test.Run(*pMachine, *pRuntime, 1);

        auto&& subRuntime = GetSubMachineRuntime(*pRuntime, pSubState);
        if (!test.IsValue(1.f) || subRuntime.exitReached || subRuntime.currentState != pInner->GetStateIndex() ||
            test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Enter, "Inner") != 2
        ) {
            SR_ERROR("AnimationTest::TestSubStateMachineReentry() : nested machine entered again must restart from its entry!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSubStateMachineExitTime() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSubState = pMachine->AddState(SRNew<SR_ANIMATIONS_NS::AnimationSubStateMachineState>());
        auto&& pAfter = pMachine->AddState(SRNew<AnimationTestConstantState>(2.f, 1.f));
        pMachine->AddTransition(pMachine->GetEntryPoint(), pSubState);
        pMachine->AddTransition(pSubState, pAfter);

        auto&& pTransition = pSubState->GetTransitions().back();
        pTransition->GetExitTime().SetHasExitTime(true);
        pTransition->GetExitTime().SetExitTime(0.75f);
        pTransition->GetExitTime().SetDuration(0.f);

        auto&& pSubMachine = pSubState->GetSubMachineMutable();
        auto&& pInner = pSubMachine->AddState(SRNew<AnimationTestConstantState>(1.f, 1.f));
        pSubMachine->AddTransition(pSubMachine->GetEntryPoint(), pInner);
        AddTransition(*pSubMachine, pInner, pSubMachine->GetExitState(), CreateBoolCondition("Done", true), 0.f);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Done", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 8);
        if (!test.IsValue(1.f)) {
            SR_ERROR("AnimationTest::TestSubStateMachineExitTime() : exit time of the nested state must not end the nested machine!");
            return false;
        }

        test.parameters.SetBool("Done", true);
        test.Run(*pMachine, *pRuntime, 2);

        if (!test.IsValue(2.f)) {
            SR_ERROR("AnimationTest::TestSubStateMachineExitTime() : transition with exit time must start after the nested machine exit!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestOnceExitTime() const {
        auto&& createMachine = [](float_t exitTime) {
            SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

            auto&& pOnce = pMachine->AddState(SRNew<AnimationTestState>(0.f, 1.f));
            auto&& pDestination = pMachine->AddState(SRNew<AnimationTestState>(10.f, 1.f));
            pOnce->SetStateName("Once");
            pOnce->SetLooping(false);

            pMachine->AddTransition(pMachine->GetEntryPoint(), pOnce);
            pMachine->AddTransition(pOnce, pDestination);

            auto&& pTransition = pOnce->GetTransitions().back();
            pTransition->GetExitTime().SetHasExitTime(true);
            pTransition->GetExitTime().SetExitTime(exitTime);
            pTransition->GetExitTime().SetDuration(0.f);

            return pMachine;
        };

        {
            auto&& pMachine = createMachine(1.5f);
            auto&& pRuntime = pMachine->CreateRuntime();
            AnimationTestMachine test;

            test.Run(*pMachine, *pRuntime, 8);
            if (!test.IsValue(0.f)) {
                SR_ERROR("AnimationTest::TestOnceExitTime() : transition started before the end of the once state!");
                return false;
            }

            test.Run(*pMachine, *pRuntime, 1);
            if (!test.IsValue(10.f)) {
                SR_ERROR("AnimationTest::TestOnceExitTime() : exit time above 1 must be reached at the end of the once state!");
                return false;
            }
        }

        {
            auto&& pMachine = createMachine(0.75f);
            auto&& pRuntime = pMachine->CreateRuntime();
            AnimationTestMachine test;

            test.Run(*pMachine, *pRuntime, 1);
            if (!pMachine->Play("Once", 0.8f, *pRuntime, &test.events)) {
                SR_ERROR("AnimationTest::TestOnceExitTime() : failed to play the once state!");
                return false;
            }

            test.Run(*pMachine, *pRuntime, 1);
            if (!test.IsValue(10.f)) {
                SR_ERROR("AnimationTest::TestOnceExitTime() : once state played after its exit time must leave on the first update!");
                return false;
            }
        }

        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pStart = pMachine->AddState(SRNew<AnimationTestConstantState>(2.f, 1.f));
        auto&& pOnce = pMachine->AddState(SRNew<AnimationTestState>(5.f, 1.f));
        auto&& pDestination = pMachine->AddState(SRNew<AnimationTestState>(10.f, 1.f));
        pOnce->SetLooping(false);

        pMachine->AddTransition(pMachine->GetEntryPoint(), pStart);
        AddTransition(*pMachine, pStart, pOnce, CreateBoolCondition("Go", true), 0.f)->SetOffset(0.9f);
        pMachine->AddTransition(pOnce, pDestination);

        auto&& pTransition = pOnce->GetTransitions().back();
        pTransition->GetExitTime().SetHasExitTime(true);
        pTransition->GetExitTime().SetExitTime(0.5f);
        pTransition->GetExitTime().SetDuration(0.f);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Go", true);
        test.Run(*pMachine, *pRuntime, 1);

        if (!test.IsValue(5.f)) {
            SR_ERROR("AnimationTest::TestOnceExitTime() : once state is not entered!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 1);
        if (!test.IsValue(10.f)) {
            SR_ERROR("AnimationTest::TestOnceExitTime() : once state started after its exit time must leave on the first update!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestInterruptionSnapshot() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSource = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pFirst = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));
        auto&& pSecond = pMachine->AddState(SRNew<AnimationTestConstantState>(20.f, 1.f));

        pMachine->AddTransition(pMachine->GetEntryPoint(), pSource);
        AddTransition(*pMachine, pSource, pSecond, CreateBoolCondition("Alt", true), 0.5f);
        AddTransition(*pMachine, pSource, pFirst, CreateBoolCondition("Go", true), 0.5f)->SetInterruptionSource(SR_ANIMATIONS_NS::AnimationInterruptionSource::Current);

        AnimationTestMachine test;
        test.parameters.Build({
            MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("Alt", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
        });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Go", true);
        test.Run(*pMachine, *pRuntime, 2);
        test.parameters.SetBool("Alt", true);

        const std::array<float_t, 4> expected = { 8.75f, 12.5f, 16.25f, 20.f };
        for (uint32_t i = 0; i < expected.size(); ++i) {
            test.Run(*pMachine, *pRuntime, 1);

            if (!test.IsValue(expected[i])) {
                SR_ERROR("AnimationTest::TestInterruptionSnapshot() : wrong value on frame {} after the interruption! Expected: {}", i, expected[i]);
                return false;
            }

            if (i + 1 == expected.size()) {
                break;
            }

            if (!pRuntime->isSourceSnapshot || pRuntime->currentState != SR_ID_INVALID || !IsPoseTranslation(pRuntime->sourcePose, 5.f)) {
                SR_ERROR("AnimationTest::TestInterruptionSnapshot() : source of the interrupting transition must stay the frozen pose!");
                return false;
            }
        }

        return true;
    }

    bool AnimationTest::TestSelfTransition() const {
        auto&& checkBlend = [](const SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime, AnimationTestMachine& test) {
            /// снимок 0.375, стейт с начала: 0.125, 0.25, 0.375, затем конец перехода
            const std::array<float_t, 4> expected = { 0.3125f, 0.3125f, 0.375f, 0.5f };
            for (uint32_t i = 0; i < expected.size(); ++i) {
                test.Run(machine, runtime, 1);
                if (!test.IsValue(expected[i])) {
                    SR_ERROR("AnimationTest::TestSelfTransition() : transition to self must blend from the pose before it! Frame: {}, expected: {}", i, expected[i]);
                    return false;
                }
            }

            if (runtime.HasTransition() ||
                test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Enter, "A") != 2 ||
                test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Exit, "A") != 1
            ) {
                SR_ERROR("AnimationTest::TestSelfTransition() : wrong events of the transition to self!");
                return false;
            }

            return true;
        };

        {
            SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

            auto&& pState = pMachine->AddState(SRNew<AnimationTestState>(0.f, 1.f));
            pState->SetStateName("A");
            pState->SetTimeScale(1.f);

            pMachine->AddTransition(pMachine->GetEntryPoint(), pState);
            AddTransition(*pMachine, pMachine->GetAnyState(), pState, CreateTriggerCondition("Again"), 0.5f);

            AnimationTestMachine test;
            test.parameters.Build({ MakeParameter("Again", SR_ANIMATIONS_NS::AnimationParameterType::Trigger) });

            auto&& pRuntime = pMachine->CreateRuntime();

            test.Run(*pMachine, *pRuntime, 3);
            test.parameters.SetTrigger("Again");

            if (!checkBlend(*pMachine, *pRuntime, test)) {
                return false;
            }
        }

        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pState = pMachine->AddState(SRNew<AnimationTestState>(0.f, 1.f));
        pState->SetStateName("A");
        pState->SetTimeScale(1.f);
        pMachine->AddTransition(pMachine->GetEntryPoint(), pState);

        AnimationTestMachine test;
        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 3);

        if (!pMachine->CrossFade("A", 0.5f, true, *pRuntime, &test.events)) {
            SR_ERROR("AnimationTest::TestSelfTransition() : crossfade failed!");
            return false;
        }

        if (!pRuntime->isSourceSnapshot || pRuntime->currentState != SR_ID_INVALID) {
            SR_ERROR("AnimationTest::TestSelfTransition() : crossfade to the current state must blend from the snapshot!");
            return false;
        }

        return checkBlend(*pMachine, *pRuntime, test);
    }

    bool AnimationTest::TestBalancedEvents() const {
        const auto enterEvent = SR_ANIMATIONS_NS::AnimationStateEventType::Enter;
        const auto exitEvent = SR_ANIMATIONS_NS::AnimationStateEventType::Exit;

        auto&& createSubMachine = [](SR_ANIMATIONS_NS::AnimationState*& pSubStateOut) {
            SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

            auto&& pSubState = pMachine->AddState(SRNew<SR_ANIMATIONS_NS::AnimationSubStateMachineState>());
            auto&& pAfter = pMachine->AddState(SRNew<AnimationTestConstantState>(2.f, 1.f));
            pSubState->SetStateName("Sub");
            pAfter->SetStateName("After");
            pMachine->AddTransition(pMachine->GetEntryPoint(), pSubState);
            AddTransition(*pMachine, pSubState, pAfter, SR_ANIMATIONS_NS::AnimationStateCondition::Ptr(), 0.f);

            auto&& pSubMachine = pSubState->GetSubMachineMutable();
            auto&& pInner = pSubMachine->AddState(SRNew<AnimationTestConstantState>(1.f, 1.f));
            pInner->SetStateName("Inner");
            pSubMachine->AddTransition(pSubMachine->GetEntryPoint(), pInner);
            AddTransition(*pSubMachine, pInner, pSubMachine->GetExitState(), CreateBoolCondition("Done", true), 0.f);

            pSubStateOut = pSubState;
            return pMachine;
        };

        {
            SR_ANIMATIONS_NS::AnimationState* pSubState = nullptr;
            auto&& pMachine = createSubMachine(pSubState);

            AnimationTestMachine test;
            test.parameters.Build({ MakeParameter("Done", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

            auto&& pRuntime = pMachine->CreateRuntime();

            test.Run(*pMachine, *pRuntime, 1);
            test.parameters.SetBool("Done", true);
            test.Run(*pMachine, *pRuntime, 2);

            const uint32_t innerExit = test.FindEvent(exitEvent, "Inner");
            const uint32_t subExit = test.FindEvent(exitEvent, "Sub");

            if (!test.IsValue(2.f) || innerExit == SR_ID_INVALID || subExit == SR_ID_INVALID || innerExit > subExit ||
                test.CountEvents(exitEvent, "Inner") != 1 || test.CountEvents(exitEvent, "Sub") != 1
            ) {
                SR_ERROR("AnimationTest::TestBalancedEvents() : nested state must exit once and before its sub-state machine!");
                return false;
            }
        }

        {
            SR_ANIMATIONS_NS::AnimationState* pSubState = nullptr;
            auto&& pMachine = createSubMachine(pSubState);

            AnimationTestMachine test;
            test.parameters.Build({ MakeParameter("Done", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

            auto&& pRuntime = pMachine->CreateRuntime();

            test.Run(*pMachine, *pRuntime, 1);

            if (!pMachine->Play("After", 0.f, *pRuntime, &test.events)) {
                SR_ERROR("AnimationTest::TestBalancedEvents() : failed to play a state!");
                return false;
            }

            if (test.CountEvents(exitEvent, "Inner") != 1 || test.CountEvents(exitEvent, "Sub") != 1 || test.CountEvents(enterEvent, "After") != 1) {
                SR_ERROR("AnimationTest::TestBalancedEvents() : Play must exit the active states of the nested machine!");
                return false;
            }
        }

        auto&& createMachine = [](SR_ANIMATIONS_NS::AnimationState*& pFirstOut, SR_ANIMATIONS_NS::AnimationState*& pSecondOut) {
            SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

            pFirstOut = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
            pSecondOut = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));
            pFirstOut->SetStateName("A");
            pSecondOut->SetStateName("B");
            pMachine->AddTransition(pMachine->GetEntryPoint(), pFirstOut);

            return pMachine;
        };

        {
            SR_ANIMATIONS_NS::AnimationState* pFirst = nullptr;
            SR_ANIMATIONS_NS::AnimationState* pSecond = nullptr;
            auto&& pMachine = createMachine(pFirst, pSecond);

            AddTransition(*pMachine, pFirst, pSecond, CreateBoolCondition("Go", true), 0.5f)->SetInterruptionSource(SR_ANIMATIONS_NS::AnimationInterruptionSource::Next);
            AddTransition(*pMachine, pSecond, pFirst, CreateBoolCondition("Back", true), 0.5f);

            AnimationTestMachine test;
            test.parameters.Build({
                MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
                MakeParameter("Back", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            });

            auto&& pRuntime = pMachine->CreateRuntime();

            test.Run(*pMachine, *pRuntime, 1);
            test.parameters.SetBool("Go", true);
            test.Run(*pMachine, *pRuntime, 1);
            test.parameters.SetBool("Go", false);
            test.parameters.SetBool("Back", true);
            test.Run(*pMachine, *pRuntime, 1);
            test.parameters.SetBool("Back", false);
            test.Run(*pMachine, *pRuntime, 4);

            if (test.CountEvents(enterEvent, "A") != 2 || test.CountEvents(exitEvent, "A") != 1 ||
                test.CountEvents(enterEvent, "B") != 1 || test.CountEvents(exitEvent, "B") != 1 ||
                pRuntime->HasTransition() || pRuntime->currentState != pFirst->GetStateIndex() || !test.IsValue(0.f)
            ) {
                SR_ERROR("AnimationTest::TestBalancedEvents() : interrupted transition back to the source must exit both states once!");
                return false;
            }
        }

        {
            SR_ANIMATIONS_NS::AnimationState* pFirst = nullptr;
            SR_ANIMATIONS_NS::AnimationState* pSecond = nullptr;
            auto&& pMachine = createMachine(pFirst, pSecond);

            AnimationTestMachine test;
            auto&& pRuntime = pMachine->CreateRuntime();

            test.Run(*pMachine, *pRuntime, 1);

            if (!pMachine->CrossFade("B", 0.5f, true, *pRuntime, &test.events) || !pMachine->Play("B", 0.f, *pRuntime, &test.events)) {
                SR_ERROR("AnimationTest::TestBalancedEvents() : crossfade or play failed!");
                return false;
            }

            if (test.CountEvents(enterEvent, "B") != 1 || test.CountEvents(exitEvent, "B") != 0 || test.CountEvents(exitEvent, "A") != 1 ||
                pRuntime->HasTransition() || pRuntime->currentState != pSecond->GetStateIndex()
            ) {
                SR_ERROR("AnimationTest::TestBalancedEvents() : Play of the crossfade destination must keep it entered once!");
                return false;
            }

            test.Run(*pMachine, *pRuntime, 1);
            if (!test.IsValue(10.f)) {
                SR_ERROR("AnimationTest::TestBalancedEvents() : played state is not evaluated!");
                return false;
            }
        }

        SR_ANIMATIONS_NS::AnimationState* pFirst = nullptr;
        SR_ANIMATIONS_NS::AnimationState* pSecond = nullptr;
        auto&& pMachine = createMachine(pFirst, pSecond);

        AnimationTestMachine test;
        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);

        if (!pMachine->CrossFade("B", 0.5f, true, *pRuntime, &test.events) || !pMachine->CrossFade("B", 0.5f, true, *pRuntime, &test.events)) {
            SR_ERROR("AnimationTest::TestBalancedEvents() : crossfade failed!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 4);

        if (test.CountEvents(enterEvent, "B") != 2 || test.CountEvents(exitEvent, "B") != 1 ||
            test.CountEvents(enterEvent, "A") != 1 || test.CountEvents(exitEvent, "A") != 1 ||
            pRuntime->HasTransition() || pRuntime->currentState != pSecond->GetStateIndex()
        ) {
            SR_ERROR("AnimationTest::TestBalancedEvents() : repeated crossfade must exit the destination before entering it again!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestDoubleCrossFade() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pFirst = pMachine->AddState(SRNew<AnimationTestConstantState>(4.f, 1.f));
        auto&& pSecond = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));
        auto&& pThird = pMachine->AddState(SRNew<AnimationTestConstantState>(20.f, 1.f));
        pFirst->SetStateName("A");
        pSecond->SetStateName("B");
        pThird->SetStateName("C");
        pMachine->AddTransition(pMachine->GetEntryPoint(), pFirst);

        AnimationTestMachine test;
        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);

        if (!pMachine->CrossFade("B", 0.5f, true, *pRuntime, &test.events) || !pMachine->CrossFade("C", 0.5f, true, *pRuntime, &test.events)) {
            SR_ERROR("AnimationTest::TestDoubleCrossFade() : crossfade failed!");
            return false;
        }

        if (!pRuntime->isSourceSnapshot || pRuntime->currentState != SR_ID_INVALID || pRuntime->transitionDestination != pThird->GetStateIndex() ||
            !IsPoseTranslation(pRuntime->sourcePose, 4.f)
        ) {
            SR_ERROR("AnimationTest::TestDoubleCrossFade() : second crossfade in a frame must blend from the pose of the first state!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 1);
        if (!test.IsValue(8.f)) {
            SR_ERROR("AnimationTest::TestDoubleCrossFade() : wrong value blended from the snapshot!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 3);
        if (!test.IsValue(20.f) || pRuntime->currentState != pThird->GetStateIndex()) {
            SR_ERROR("AnimationTest::TestDoubleCrossFade() : crossfade did not finish!");
            return false;
        }

        if (!pMachine->Play("A", 0.f, *pRuntime, &test.events) || !pMachine->CrossFade("A", 0.5f, true, *pRuntime, &test.events)) {
            SR_ERROR("AnimationTest::TestDoubleCrossFade() : play or crossfade failed!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 1);
        if (pRuntime->HasTransition() || pRuntime->currentState != pFirst->GetStateIndex() || !test.IsValue(4.f)) {
            SR_ERROR("AnimationTest::TestDoubleCrossFade() : crossfade without a pose to blend from must be instant!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestRootExitBlend() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pState = pMachine->AddState(SRNew<AnimationTestConstantState>(1.f, 1.f));
        pState->SetStateName("State");

        pMachine->AddTransition(pMachine->GetEntryPoint(), pState);
        AddTransition(*pMachine, pState, pMachine->GetExitState(), CreateBoolCondition("Restart", true), 0.5f);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Restart", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Restart", true);
        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Restart", false);

        if (!pRuntime->HasTransition() || !pRuntime->isSourceSnapshot || pRuntime->transitionDestination != pState->GetStateIndex() ||
            test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Enter, "State") != 2 ||
            test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Exit, "State") != 1
        ) {
            SR_ERROR("AnimationTest::TestRootExitBlend() : exit of the root machine must blend into the entry state!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 2);
        if (!pRuntime->HasTransition()) {
            SR_ERROR("AnimationTest::TestRootExitBlend() : transition through exit finished before its duration!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 1);
        if (pRuntime->HasTransition() || pRuntime->currentState != pState->GetStateIndex() || !test.IsValue(1.f) ||
            test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Enter, "State") != 2 ||
            test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Exit, "State") != 1
        ) {
            SR_ERROR("AnimationTest::TestRootExitBlend() : transition through exit did not finish after its duration!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestLoadingDestination() const {
        auto&& createMachine = [](SR_ANIMATIONS_NS::AnimationState*& pDestinationOut, float_t duration) {
            SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

            auto&& pSource = pMachine->AddState(SRNew<AnimationTestState>(2.f, 1.f));
            pDestinationOut = pMachine->AddState(SRNew<AnimationTestState>(10.f, 1.f));
            pMachine->AddTransition(pMachine->GetEntryPoint(), pSource);
            AddTransition(*pMachine, pSource, pDestinationOut, CreateBoolCondition("Go", true), duration);

            return pMachine;
        };

        {
            SR_ANIMATIONS_NS::AnimationState* pDestination = nullptr;
            auto&& pMachine = createMachine(pDestination, 0.5f);

            AnimationTestMachine test;
            test.parameters.Build({ MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

            auto&& pRuntime = pMachine->CreateRuntime();
            auto&& destinationRuntime = GetTestStateRuntime(*pRuntime, pDestination);
            destinationRuntime.isReady = false;

            test.Run(*pMachine, *pRuntime, 1);
            test.parameters.SetBool("Go", true);
            test.Run(*pMachine, *pRuntime, 3);

            if (!pRuntime->HasTransition() || !SR_EQUALS(pRuntime->transitionTime, 0.f) || !test.IsValue(2.f)) {
                SR_ERROR("AnimationTest::TestLoadingDestination() : transition must wait while its destination is loading!");
                return false;
            }

            destinationRuntime.isReady = true;

            const std::array<float_t, 4> expected = { 4.f, 6.f, 8.f, 10.f };
            for (uint32_t i = 0; i < expected.size(); ++i) {
                test.Run(*pMachine, *pRuntime, 1);
                if (!test.IsValue(expected[i]) || pRuntime->HasTransition() != (i + 1 < expected.size())) {
                    SR_ERROR("AnimationTest::TestLoadingDestination() : transition must take its full duration after the destination is ready! Expected: {}", expected[i]);
                    return false;
                }
            }
        }

        {
            SR_ANIMATIONS_NS::AnimationState* pDestination = nullptr;
            auto&& pMachine = createMachine(pDestination, 0.f);

            AnimationTestMachine test;
            test.parameters.Build({ MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

            auto&& pRuntime = pMachine->CreateRuntime();
            auto&& destinationRuntime = GetTestStateRuntime(*pRuntime, pDestination);
            destinationRuntime.isReady = false;

            test.Run(*pMachine, *pRuntime, 1);
            test.parameters.SetBool("Go", true);
            test.Run(*pMachine, *pRuntime, 2);

            if (!pRuntime->HasTransition() || !test.IsValue(2.f)) {
                SR_ERROR("AnimationTest::TestLoadingDestination() : instant transition must wait while its destination is loading!");
                return false;
            }

            destinationRuntime.isReady = true;
            test.Run(*pMachine, *pRuntime, 1);

            if (pRuntime->HasTransition() || !test.IsValue(10.f)) {
                SR_ERROR("AnimationTest::TestLoadingDestination() : instant transition must finish when its destination is ready!");
                return false;
            }
        }

        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        auto&& pState = pMachine->AddState(SRNew<AnimationTestState>(10.f, 1.f));
        pMachine->AddTransition(pMachine->GetEntryPoint(), pState);

        AnimationTestMachine test;
        auto&& pRuntime = pMachine->CreateRuntime();
        GetTestStateRuntime(*pRuntime, pState).isReady = false;

        if (test.RunFrame(*pMachine, *pRuntime) || !test.IsValue(0.f)) {
            SR_ERROR("AnimationTest::TestLoadingDestination() : machine without a ready state must give no pose!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSubStateMachineSelfTransition() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSubState = pMachine->AddState(SRNew<SR_ANIMATIONS_NS::AnimationSubStateMachineState>());
        pMachine->AddTransition(pMachine->GetEntryPoint(), pSubState);
        AddTransition(*pMachine, pMachine->GetAnyState(), pSubState, CreateTriggerCondition("Again"), 0.5f);

        auto&& pSubMachine = pSubState->GetSubMachineMutable();
        auto&& pFirst = pSubMachine->AddState(SRNew<AnimationTestConstantState>(1.f, 1.f));
        auto&& pSecond = pSubMachine->AddState(SRNew<AnimationTestConstantState>(3.f, 1.f));
        pSubMachine->AddTransition(pSubMachine->GetEntryPoint(), pFirst);
        AddTransition(*pSubMachine, pFirst, pSecond, SR_ANIMATIONS_NS::AnimationStateCondition::Ptr(), 1.f);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Again", SR_ANIMATIONS_NS::AnimationParameterType::Trigger) });

        auto&& pRuntime = pMachine->CreateRuntime();
        auto&& subRuntime = GetSubMachineRuntime(*pRuntime, pSubState);

        auto&& isInnerTransitionTime = [&](float_t expected) {
            return subRuntime.HasTransition() && SR_EQUALS(subRuntime.transitionTime, expected);
        };

        test.Run(*pMachine, *pRuntime, 2);
        if (!isInnerTransitionTime(test.context.dt)) {
            SR_ERROR("AnimationTest::TestSubStateMachineSelfTransition() : nested machine must be updated once per frame! Time: {}", subRuntime.transitionTime);
            return false;
        }

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetTrigger("Again");
        test.Run(*pMachine, *pRuntime, 1);

        if (!pRuntime->isSourceSnapshot || subRuntime.HasTransition() || subRuntime.currentState != pFirst->GetStateIndex()) {
            SR_ERROR("AnimationTest::TestSubStateMachineSelfTransition() : nested machine must restart on the transition to self!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 1);
        if (!isInnerTransitionTime(test.context.dt)) {
            SR_ERROR("AnimationTest::TestSubStateMachineSelfTransition() : nested machine must be updated once per frame during the transition to self! Time: {}", subRuntime.transitionTime);
            return false;
        }

        test.Run(*pMachine, *pRuntime, 1);
        if (!isInnerTransitionTime(2.f * test.context.dt)) {
            SR_ERROR("AnimationTest::TestSubStateMachineSelfTransition() : nested machine must be updated once per frame during the transition to self! Time: {}", subRuntime.transitionTime);
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSharedNodeSyncWeight() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pTop = new SR_ANIMATIONS_NS::AnimationBlendNode();
        pTop->SetAlpha(1.f);

        auto&& pMiddle = new SR_ANIMATIONS_NS::AnimationBlendNode();
        pMiddle->SetAlpha(0.25f);

        /// первый потребитель запрашивает общий узел с весом 0, второй - с 0.75
        const uint32_t top = pGraph->AddNode(pTop);
        const uint32_t middle = pGraph->AddNode(pMiddle);
        const uint32_t shared = pGraph->AddNode(new AnimationTestPhaseNode(1.f, "Sync"));
        pGraph->Link(shared, top, 0);
        pGraph->Link(middle, top, 1);
        pGraph->Link(shared, middle, 0);
        pGraph->Link(pGraph->AddNode(new AnimationTestPhaseNode(2.f, "Sync")), middle, 1);
        pGraph->Link(top, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(test.context.dt)) {
            SR_ERROR("AnimationTest::TestSharedNodeSyncWeight() : shared node must lead the sync group with the biggest weight of its consumers!");
            return false;
        }

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(2.f * test.context.dt)) {
            SR_ERROR("AnimationTest::TestSharedNodeSyncWeight() : follower must keep the phase of the shared node!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestMachineSyncWeight() const {
        auto&& pGraphState = SRNew<SR_ANIMATIONS_NS::AnimationGraphState>();
        auto&& stateGraph = *pGraphState->GetSubGraph();
        LinkNodes(stateGraph, AddNativeNode(stateGraph, new AnimationTestPhaseNode(1.f, "Sync")), FindOutputNode(stateGraph), 0);

        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        pMachine->AddTransition(pMachine->GetEntryPoint(), pMachine->AddState(pGraphState));

        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pBlend = new SR_ANIMATIONS_NS::AnimationBlendNode();
        pBlend->SetAlpha(0.25f);

        const uint32_t blend = pGraph->AddNode(pBlend);
        pGraph->Link(pGraph->AddNode(new AnimationTestPhaseNode(2.f, "Sync")), blend, 0);
        pGraph->Link(AddMachineNode(*pGraph, pMachine), blend, 1);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);
        test.context.pInstance = &instance;

        /// лидер - узел 2 с, вес 0.75: фаза dt / 2 у обоих входов
        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(0.5f * test.context.dt)) {
            SR_ERROR("AnimationTest::TestMachineSyncWeight() : node inside a state must propose the weight of the machine branch!");
            return false;
        }

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(test.context.dt)) {
            SR_ERROR("AnimationTest::TestMachineSyncWeight() : node inside a state must follow the leader of the root graph!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestGraphStateReset() const {
        auto&& pCounting = new AnimationTestCountingNode(0.f);

        auto&& pGraphState = SRNew<SR_ANIMATIONS_NS::AnimationGraphState>();
        auto&& stateGraph = *pGraphState->GetSubGraph();
        LinkNodes(stateGraph, AddNativeNode(stateGraph, pCounting), FindOutputNode(stateGraph), 0);

        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        auto&& pState = pMachine->AddState(pGraphState);
        auto&& pOther = pMachine->AddState(SRNew<AnimationTestConstantState>(5.f, 1.f));
        pMachine->AddTransition(pMachine->GetEntryPoint(), pState);
        AddTransition(*pMachine, pState, pOther, CreateBoolCondition("Go", true), 0.f);
        AddTransition(*pMachine, pOther, pState, CreateBoolCondition("Back", true), 0.f);

        AnimationTestMachine test;
        test.parameters.Build({
            MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("Back", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
        });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 3);

        auto&& pNodeRuntime = pCounting->pLastRuntime;
        if (!pNodeRuntime || !test.IsValue(3.f * test.context.dt)) {
            SR_ERROR("AnimationTest::TestGraphStateReset() : graph state is not played!");
            return false;
        }

        test.parameters.SetBool("Go", true);
        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Go", false);
        test.parameters.SetBool("Back", true);
        test.Run(*pMachine, *pRuntime, 1);

        if (pCounting->pLastRuntime != pNodeRuntime || !SR_EQUALS(pNodeRuntime->time, test.context.dt) || !test.IsValue(test.context.dt)) {
            SR_ERROR("AnimationTest::TestGraphStateReset() : graph state entered again must reset its nested runtime in place!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestMachineWithoutPose() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        auto&& pState = pMachine->AddState(SRNew<AnimationTestState>(6.f, 1.f));
        pState->SetWritesPose(false);
        pMachine->AddTransition(pMachine->GetEntryPoint(), pState);

        {
            AnimationTestMachine test;
            auto&& pRuntime = pMachine->CreateRuntime();
            if (test.RunFrame(*pMachine, *pRuntime)) {
                SR_ERROR("AnimationTest::TestMachineWithoutPose() : machine with a state without pose must give no pose!");
                return false;
            }
        }

        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        const uint32_t blend = pGraph->AddNode(new SR_ANIMATIONS_NS::AnimationBlendNode());
        pGraph->Link(pGraph->AddNode(new AnimationTestValueNode(8.f)), blend, 0);
        pGraph->Link(AddMachineNode(*pGraph, pMachine), blend, 1);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(8.f)) {
            SR_ERROR("AnimationTest::TestMachineWithoutPose() : machine node without pose must not blend the reference pose!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestRetargetAlignment() const {
        const SR_MATH_NS::Quaternion rotation = SR_MATH_NS::Quaternion::AngleAxis(73.f, SR_MATH_NS::FVector3(1.f, 2.f, -0.5f).Normalized());

        auto&& checkAlignment = [&rotation](const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& from, SR_UTILS_NS::StringView name) {
            SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> to;
            for (auto&& direction : from) {
                to.emplace_back(rotation * direction);
            }

            const SR_MATH_NS::Quaternion alignment = SR_ANIMATIONS_NS::RetargetReferencePoseDeltaAlgorithm::FitAlignment(from, to);
            for (uint32_t i = 0; i < from.size(); ++i) {
                const float_t angle = SR_MATH_NS::FVector3::Angle(alignment * from[i], to[i]);
                if (angle > 0.1f) {
                    SR_ERROR("AnimationTest::TestRetargetAlignment() : {} - direction {} is not aligned, error {} degrees!", name, i, angle);
                    return false;
                }
            }

            return true;
        };

        /// потомки в близких направлениях: первичное направление - их сумма
        if (!checkAlignment({ SR_MATH_NS::FVector3(1.f, 0.f, 0.f), SR_MATH_NS::FVector3(0.9f, 0.3f, 0.f).Normalized(), SR_MATH_NS::FVector3(0.8f, -0.2f, 0.4f).Normalized() }, "fan")) {
            return false;
        }

        /// потомки в разные стороны: первичное направление - первый потомок
        if (!checkAlignment({ SR_MATH_NS::FVector3(0.f, 1.f, 0.f), SR_MATH_NS::FVector3(1.f, -0.3f, 0.f).Normalized(), SR_MATH_NS::FVector3(-1.f, -0.3f, 0.f).Normalized() }, "spread")) {
            return false;
        }

        if (!checkAlignment({ SR_MATH_NS::FVector3(0.f, 0.f, 1.f) }, "single")) {
            return false;
        }

        /// направления симметричны, но не совмещаются одним поворотом: результат не должен наклонять ось симметрии вбок при любом порядке
        const SR_MATH_NS::FVector3 up = SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
        const SR_MATH_NS::FVector3 fromLeft = SR_MATH_NS::FVector3(1.f, -0.15f, 0.07f).Normalized();
        const SR_MATH_NS::FVector3 fromRight = SR_MATH_NS::FVector3(-1.f, -0.15f, 0.07f).Normalized();
        const SR_MATH_NS::FVector3 toLeft = SR_MATH_NS::FVector3(0.76f, -0.63f, -0.15f).Normalized();
        const SR_MATH_NS::FVector3 toRight = SR_MATH_NS::FVector3(-0.76f, -0.63f, -0.15f).Normalized();

        const SR_MATH_NS::Quaternion symmetric = SR_ANIMATIONS_NS::RetargetReferencePoseDeltaAlgorithm::FitAlignment({ fromRight, up, fromLeft }, { toRight, up, toLeft });
        const SR_MATH_NS::FVector3 alignedUp = symmetric * up;
        if (SR_MATH_NS::Abs(alignedUp.x) > 0.01f) {
            SR_ERROR("AnimationTest::TestRetargetAlignment() : symmetric directions tilt the symmetry axis sideways, x = {}!", alignedUp.x);
            return false;
        }

        return true;
    }

    bool AnimationTest::TestRetargetTwoBoneIK() const {
        auto&& checkSolve = [](const SR_MATH_NS::FVector3& midPos, const SR_MATH_NS::FVector3& tipPos, const SR_MATH_NS::FVector3& targetPos, SR_UTILS_NS::StringView name) {
            const SR_MATH_NS::FVector3 rootPos = SR_MATH_NS::FVector3::Zero();
            const SR_MATH_NS::FVector3 bendDirection = SR_MATH_NS::FVector3(0.f, 0.f, 1.f);
            const SR_MATH_NS::Quaternion rootOriginal = SR_MATH_NS::Quaternion::AngleAxis(30.f, SR_MATH_NS::FVector3(0.3f, 1.f, 0.2f).Normalized());
            const SR_MATH_NS::Quaternion midOriginal = SR_MATH_NS::Quaternion::AngleAxis(-50.f, SR_MATH_NS::FVector3(1.f, 0.4f, -0.3f).Normalized());

            SR_MATH_NS::Quaternion rootWorld = rootOriginal;
            SR_MATH_NS::Quaternion midWorld = midOriginal;
            SR_ANIMATIONS_NS::RetargetIKCorrection::SolveTwoBoneRotations(rootPos, midPos, tipPos, targetPos, bendDirection, rootWorld, midWorld);

            const SR_MATH_NS::FVector3 solvedMid = rootPos + rootWorld * (rootOriginal.Inverse() * (midPos - rootPos));
            const SR_MATH_NS::FVector3 solvedTip = solvedMid + midWorld * (midOriginal.Inverse() * (tipPos - midPos));
            if ((solvedTip - targetPos).Magnitude() > 0.001f) {
                SR_ERROR("AnimationTest::TestRetargetTwoBoneIK() : {} - tip misses the target by {}!", name, (solvedTip - targetPos).Magnitude());
                return false;
            }

            /// изменение локального поворота середины - вращение вокруг одной оси, лежащей поперёк плоскости сгиба
            const SR_MATH_NS::Quaternion localChange = (rootWorld.Inverse() * midWorld * (rootOriginal.Inverse() * midOriginal).Inverse()).NormalizeSafe();
            const SR_MATH_NS::FVector3 solvedUpper = (solvedMid - rootPos).Normalized();
            const SR_MATH_NS::FVector3 solvedLower = (solvedTip - solvedMid).Normalized();
            const SR_MATH_NS::FVector3 solvedHinge = rootWorld.Inverse() * SR_MATH_NS::FVector3::Cross(solvedUpper, solvedLower).Normalized();
            if ((localChange * solvedHinge - solvedHinge).Magnitude() > 0.001f) {
                SR_ERROR("AnimationTest::TestRetargetTwoBoneIK() : {} - middle joint is twisted, not only bent!", name);
                return false;
            }

            const SR_MATH_NS::FVector3 targetDirection = targetPos.Normalized();
            const SR_MATH_NS::FVector3 midOffset = SR_MATH_NS::ProjectOnPlane(solvedMid - rootPos, targetDirection);
            if (SR_MATH_NS::FVector3::Dot(midOffset, SR_MATH_NS::ProjectOnPlane(bendDirection, targetDirection)) <= 0.f) {
                SR_ERROR("AnimationTest::TestRetargetTwoBoneIK() : {} - middle joint bends away from the bend direction!", name);
                return false;
            }

            return true;
        };

        if (!checkSolve(SR_MATH_NS::FVector3(0.f, -0.45f, 0.05f), SR_MATH_NS::FVector3(0.f, -0.88f, 0.f), SR_MATH_NS::FVector3(0.15f, -0.55f, 0.25f), "bent")) {
            return false;
        }

        if (!checkSolve(SR_MATH_NS::FVector3(0.f, -0.45f, 0.f), SR_MATH_NS::FVector3(0.f, -0.9f, 0.f), SR_MATH_NS::FVector3(0.f, -0.6f, 0.1f), "straight")) {
            return false;
        }

        return true;
    }

    bool AnimationTest::TestBlendByIntRetarget() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pBlend = new SR_ANIMATIONS_NS::AnimationBlendByIntNode();
        pBlend->SetPoseCount(3);
        pBlend->SetBlendTime(0.5f);

        const uint32_t blend = pGraph->AddNode(pBlend);
        LinkPins(*pGraph, AddParameterNode(*pGraph, "Index", SR_ANIMATIONS_NS::AnimationParameterType::Int), 0, blend, 0);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("A", 1.f)), blend, 1);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("B", 2.f)), blend, 2);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("C", 3.f)), blend, 3);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Index", SR_ANIMATIONS_NS::AnimationParameterType::Int) });

        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        const std::array<int32_t, 7> indices = { 0, 1, 1, 2, 2, 2, 2 };
        const std::array<std::array<float_t, 3>, 7> expected = {{
            { 1.f, 0.f, 0.f },
            { 0.75f, 0.25f, 0.f },
            { 0.5f, 0.5f, 0.f },
            { 0.375f, 0.375f, 0.25f },
            { 0.25f, 0.25f, 0.5f },
            { 0.125f, 0.125f, 0.75f },
            { 0.f, 0.f, 1.f },
        }};

        for (uint32_t frame = 0; frame < indices.size(); ++frame) {
            test.parameters.SetInt("Index", indices[frame]);

            if (!RunPoseGraph(instance, *pGraph, test, 1)) {
                SR_ERROR("AnimationTest::TestBlendByIntRetarget() : failed to run the graph!");
                return false;
            }

            auto&& pRuntime = dynamic_cast<SR_ANIMATIONS_NS::AnimationBlendListRuntime*>(instance.FindNodeRuntime(blend));
            if (!pRuntime || pRuntime->weights.size() != 3) {
                SR_ERROR("AnimationTest::TestBlendByIntRetarget() : runtime of the blend node is not found!");
                return false;
            }

            float_t sum = 0.f;
            float_t value = 0.f;

            for (uint32_t i = 0; i < 3; ++i) {
                if (!SR_EQUALS(pRuntime->weights[i], expected[frame][i])) {
                    SR_ERROR("AnimationTest::TestBlendByIntRetarget() : wrong weight {} on frame {}! Expected: {}, actual: {}", i, frame, expected[frame][i], pRuntime->weights[i]);
                    return false;
                }
                sum += pRuntime->weights[i];
                value += pRuntime->weights[i] * static_cast<float_t>(i + 1);
            }

            if (!SR_EQUALS(sum, 1.f) || !test.IsValue(value)) {
                SR_ERROR("AnimationTest::TestBlendByIntRetarget() : weights must sum to 1 on frame {}! Sum: {}", frame, sum);
                return false;
            }
        }

        return true;
    }

    bool AnimationTest::TestBlendSpaceOrder() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pBlendSpace = new SR_ANIMATIONS_NS::AnimationBlendSpace1DNode();
        for (uint32_t i = 0; i < 3; ++i) {
            pBlendSpace->GetSamples().emplace_back().position = SR_MATH_NS::FVector2(static_cast<float_t>(i), 0.f);
        }

        /// у точек нет клипов: blend space позы не даёт, и Blend отдаёт первый вход
        const uint32_t blend = pGraph->AddNode(new SR_ANIMATIONS_NS::AnimationBlendNode());
        const uint32_t blendSpace = pGraph->AddNode(pBlendSpace);
        pGraph->Link(pGraph->AddNode(new AnimationTestValueNode(1.f)), blend, 0);
        pGraph->Link(blendSpace, blend, 1);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        auto&& isRuntime = [](const SR_ANIMATIONS_NS::AnimationBlendSpaceRuntime* pRuntime, std::span<const uint32_t> order, std::span<const float_t> weights) {
            if (!pRuntime || pRuntime->order.size() != order.size() || pRuntime->weights.size() != weights.size()) {
                return false;
            }
            for (uint32_t i = 0; i < order.size(); ++i) {
                if (pRuntime->order[i] != order[i] || !SR_EQUALS(pRuntime->weights[i], weights[i])) {
                    return false;
                }
            }
            return true;
        };

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !isRuntime(dynamic_cast<SR_ANIMATIONS_NS::AnimationBlendSpaceRuntime*>(instance.FindNodeRuntime(blendSpace)),
            std::array<uint32_t, 3> { 0, 1, 2 }, std::array<float_t, 3> { 1.f, 0.f, 0.f })
        ) {
            SR_ERROR("AnimationTest::TestBlendSpaceOrder() : wrong initial order of the samples!");
            return false;
        }

        pBlendSpace->GetSamples()[0].position.x = 5.f;

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !isRuntime(dynamic_cast<SR_ANIMATIONS_NS::AnimationBlendSpaceRuntime*>(instance.FindNodeRuntime(blendSpace)),
            std::array<uint32_t, 3> { 1, 2, 0 }, std::array<float_t, 3> { 0.f, 1.f, 0.f })
        ) {
            SR_ERROR("AnimationTest::TestBlendSpaceOrder() : order must follow the changed position without rebuilding the instance!");
            return false;
        }

        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationBlendSample> samples;
        for (const float_t x : std::array<float_t, 3> { 5.f, 1.f, 3.f }) {
            samples.emplace_back().position = SR_MATH_NS::FVector2(x, 0.f);
        }

        SR_UTILS_NS::Vector<uint32_t> order = { 0, 1, 2 };
        SR_ANIMATIONS_NS::AnimationBlendSpaceNode::SortByX(samples, order);

        if (order.size() != 3 || order[0] != 1 || order[1] != 2 || order[2] != 0) {
            SR_ERROR("AnimationTest::TestBlendSpaceOrder() : samples are not sorted by X!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestScalarWrite() const {
        struct ScalarCase {
            SR_UTILS_NS::Reflection::TypeKind kind;
            float_t value = 0.f;
            float_t expected = 0.f;
        };

        const std::array<ScalarCase, 15> cases = {{
            { SR_UTILS_NS::Reflection::TypeKind::Int8, 1000.f, 127.f },
            { SR_UTILS_NS::Reflection::TypeKind::Int8, -1000.f, -128.f },
            { SR_UTILS_NS::Reflection::TypeKind::UInt8, -5.f, 0.f },
            { SR_UTILS_NS::Reflection::TypeKind::UInt8, 300.f, 255.f },
            { SR_UTILS_NS::Reflection::TypeKind::Int16, -40000.f, -32768.f },
            { SR_UTILS_NS::Reflection::TypeKind::UInt16, 70000.f, 65535.f },
            { SR_UTILS_NS::Reflection::TypeKind::Int32, std::numeric_limits<float_t>::quiet_NaN(), 0.f },
            { SR_UTILS_NS::Reflection::TypeKind::Int32, 3e9f, static_cast<float_t>(std::numeric_limits<int32_t>::max()) },
            { SR_UTILS_NS::Reflection::TypeKind::Int32, 2.6f, 3.f },
            { SR_UTILS_NS::Reflection::TypeKind::UInt32, -1.f, 0.f },
            { SR_UTILS_NS::Reflection::TypeKind::Int64, 1e19f, static_cast<float_t>(std::numeric_limits<int64_t>::max()) },
            { SR_UTILS_NS::Reflection::TypeKind::UInt64, -1.f, 0.f },
            { SR_UTILS_NS::Reflection::TypeKind::UInt64, std::numeric_limits<float_t>::quiet_NaN(), 0.f },
            { SR_UTILS_NS::Reflection::TypeKind::Bool, 0.5f, 1.f },
            { SR_UTILS_NS::Reflection::TypeKind::Bool, 0.f, 0.f },
        }};

        for (uint32_t i = 0; i < cases.size(); ++i) {
            uint64_t data = 0;
            SR_ANIMATIONS_NS::AnimationScalar::Write(cases[i].kind, cases[i].value, &data);

            const float_t result = SR_ANIMATIONS_NS::AnimationScalar::Read(cases[i].kind, &data);
            if (!SR_EQUALS(result, cases[i].expected)) {
                SR_ERROR("AnimationTest::TestScalarWrite() : wrong value of case {}! Expected: {}, actual: {}", i, cases[i].expected, result);
                return false;
            }
        }

        return true;
    }

    bool AnimationTest::TestSubGraphSharedInput() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pCounting = new AnimationTestCountingNode(4.f);
        auto&& pSubGraphNode = new SR_ANIMATIONS_NS::AnimationSubGraphNode();
        const uint32_t subGraph = pGraph->AddNode(pSubGraphNode);
        pGraph->Link(pGraph->AddNode(pCounting), subGraph, 0);
        pGraph->Link(subGraph, pGraph->FindOutputNode(), 0);

        auto&& nested = *pSubGraphNode->GetSubGraph();
        const uint32_t blend = AddNativeNode(nested, new SR_ANIMATIONS_NS::AnimationBlendNode());
        LinkNodes(nested, AddNativeNode(nested, new SR_ANIMATIONS_NS::AnimationInputPoseNode()), blend, 0);
        LinkNodes(nested, AddNativeNode(nested, new SR_ANIMATIONS_NS::AnimationInputPoseNode()), blend, 1);
        LinkNodes(nested, blend, FindOutputNode(nested), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 2) || !test.IsValue(4.f + 2.f * test.context.dt)) {
            SR_ERROR("AnimationTest::TestSubGraphSharedInput() : wrong pose of the shared input!");
            return false;
        }

        if (pCounting->updateCount != 2 || pCounting->evaluateCount != 2) {
            SR_ERROR("AnimationTest::TestSubGraphSharedInput() : input read by two Input Pose nodes must be evaluated once per frame! Updates: {}, evaluations: {}",
                pCounting->updateCount, pCounting->evaluateCount);
            return false;
        }

        return true;
    }

    bool AnimationTest::TestGraphStateLazyEvaluation() const {
        auto&& pCounting = new AnimationTestCountingNode(5.f);

        auto&& pBlend = new SR_ANIMATIONS_NS::AnimationBlendNode();
        pBlend->SetAlpha(0.f);

        auto&& pGraphState = SRNew<SR_ANIMATIONS_NS::AnimationGraphState>();
        auto&& stateGraph = *pGraphState->GetSubGraph();
        const uint32_t blend = AddNativeNode(stateGraph, pBlend);
        LinkNodes(stateGraph, AddNativeNode(stateGraph, new AnimationTestValueNode(2.f)), blend, 0);
        LinkNodes(stateGraph, AddNativeNode(stateGraph, pCounting), blend, 1);
        LinkNodes(stateGraph, blend, FindOutputNode(stateGraph), 0);

        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        pMachine->AddTransition(pMachine->GetEntryPoint(), pMachine->AddState(pGraphState));

        AnimationTestMachine test;
        auto&& pRuntime = pMachine->CreateRuntime();
        test.Run(*pMachine, *pRuntime, 2);

        if (!test.IsValue(2.f) || pCounting->updateCount != 2 || pCounting->evaluateCount != 0) {
            SR_ERROR("AnimationTest::TestGraphStateLazyEvaluation() : input with zero weight must be updated but not evaluated! Updates: {}, evaluations: {}",
                pCounting->updateCount, pCounting->evaluateCount);
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSlotReplay() const {
        const SR_UTILS_NS::Path path = CoreResLoader::GetCachePath().Concat("AnimationTestSlotClip.animation");

        const SR_UTILS_NS::StringView clipFile =
            "sra format\n"
            "use tabs: true\n"
            "0-r:Root\n"
            "\t1-o:asset\n"
            "\t\t2-v:type\n"
            "\t\t\t3-s:AnimationClip\n"
            "\t\t2-o:ptr\n"
            "\t\t\t3-o:data\n"
            "\t\t\t\t4-v:type\n"
            "\t\t\t\t\t5-s:AnimationClipData\n"
            "\t\t\t\t4-o:ptr\n"
            "\t\t\t\t\t5-v:clipName\n"
            "\t\t\t\t\t\t6-s:Slot Take\n";

        if (!SR_UTILS_NS::FileSystem::WriteToFile(path.View(), clipFile)) {
            SR_ERROR("AnimationTest::TestSlotReplay() : failed to write test file!");
            return false;
        }

        auto&& pSlot = new SR_ANIMATIONS_NS::AnimationSlotNode();
        const SR_FLUX_NS::FluxNativeNode::Ptr pSlotHolder(pSlot);

        SR_ANIMATIONS_NS::AnimationSlotRuntime runtime;

        if (!pSlot->Play(runtime, path) || !runtime.isPlaying || !SR_EQUALS(runtime.elapsed, 0.f)) {
            SR_ERROR("AnimationTest::TestSlotReplay() : slot must start its blend-in from zero!");
            return false;
        }

        /// время входа слота по умолчанию - 0.2 с
        runtime.weight = 0.5f;

        if (!pSlot->Play(runtime, path) || !runtime.isPlaying || !SR_EQUALS(runtime.elapsed, 0.1f)) {
            SR_ERROR("AnimationTest::TestSlotReplay() : replay during blend-in must continue from the current weight! Elapsed: {}", runtime.elapsed);
            return false;
        }

        return true;
    }

    bool AnimationTest::TestFailedClip() const {
        auto&& pSkeleton = SR_UTILS_NS::Factory::Instance().Create<SR_ANIMATIONS_NS::Skeleton>();
        if (!pSkeleton) {
            SR_ERROR("AnimationTest::TestFailedClip() : failed to create a skeleton!");
            return false;
        }

        SR_UTILS_NS::AssetSlot clip(SR_ANIMATIONS_NS::AnimationClip::GetClassStaticName(), SR_ANIMATIONS_NS::AnimationClipData::GetClassStaticName());
        clip.SetEmbedded(SR_UTILS_NS::AssetData::Ptr(new SR_ANIMATIONS_NS::AnimationClipData()));

        AnimationTestMachine test;
        test.context.pSkeleton = pSkeleton.Get();

        const bool isSuccess = CheckFailedClip(test, clip);

        /// компонент без объекта освобождается только через OnDestroy
        pSkeleton->OnDestroy();

        return isSuccess;
    }

    bool AnimationTest::CheckFailedClip(AnimationTestMachine& test, SR_UTILS_NS::AssetSlot& clip) {
        SR_ANIMATIONS_NS::AnimationClipStateRuntime clipRuntime;
        if (SR_ANIMATIONS_NS::AnimationClipPlayback::Bind(test.context, clipRuntime, clip) || !clipRuntime.isFailed || clipRuntime.isWaiting || clipRuntime.HasPose()) {
            SR_ERROR("AnimationTest::CheckFailedClip() : clip without channels must fail to bind!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        auto&& pState = pMachine->AddState(SRNew<SR_ANIMATIONS_NS::AnimationClipState>());
        pState->SetClip(clip);
        pMachine->AddTransition(pMachine->GetEntryPoint(), pState);

        auto&& pRuntime = pMachine->CreateRuntime();

        if (test.RunFrame(*pMachine, *pRuntime) || pRuntime->states[pState->GetStateIndex()]->HasPose()) {
            SR_ERROR("AnimationTest::CheckFailedClip() : clip state that failed to bind must give no pose!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestBindingReport() const {
        SR_ANIMATIONS_NS::AnimationClipData::Ptr pClip = new SR_ANIMATIONS_NS::AnimationClipData();

        auto&& pChannels = pClip->GetChannels(nullptr);
        if (!pChannels) {
            SR_ERROR("AnimationTest::TestBindingReport() : channels of the clip without source are not available!");
            return false;
        }

        if (!pClip->TryMarkBindingReported(*pChannels) || pClip->TryMarkBindingReported(*pChannels)) {
            SR_ERROR("AnimationTest::TestBindingReport() : binding errors must be reported once per channels!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationClipData::Channels otherChannels;
        if (!pClip->TryMarkBindingReported(otherChannels) || !pClip->TryMarkBindingReported(*pChannels) || pClip->TryMarkBindingReported(*pChannels)) {
            SR_ERROR("AnimationTest::TestBindingReport() : other channels must be reported again!");
            return false;
        }

        const uint64_t revision = pClip->GetRevision();
        pClip->OnPostLoad();

        auto&& pReloadedChannels = pClip->GetChannels(nullptr);
        if (!pReloadedChannels || pClip->GetRevision() == revision || !pClip->TryMarkBindingReported(*pReloadedChannels)) {
            SR_ERROR("AnimationTest::TestBindingReport() : reloaded channels must be reported again!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestKeysPool() const {
        SR_ANIMATIONS_NS::KeysPool pool(5);

        auto&& first = pool.AllocateUnionKeys(2);
        auto&& second = pool.AllocateUnionKeys(3);

        if (first.size() != 2 || second.size() != 3 || second.data() != first.data() + first.size()) {
            SR_ERROR("AnimationTest::TestKeysPool() : allocated ranges must follow each other without overlap!");
            return false;
        }

        for (uint32_t i = 0; i < first.size(); ++i) {
            first[i].time = static_cast<float_t>(i);
        }

        for (uint32_t i = 0; i < second.size(); ++i) {
            second[i].time = static_cast<float_t>(10 + i);
        }

        auto&& keys = pool.GetKeys(0, 5);
        const std::array<float_t, 5> expected = { 0.f, 1.f, 10.f, 11.f, 12.f };
        for (uint32_t i = 0; i < expected.size(); ++i) {
            if (!SR_EQUALS(keys[i].time, expected[i])) {
                SR_ERROR("AnimationTest::TestKeysPool() : keys of different ranges overlap!");
                return false;
            }
        }

        return true;
    }

    bool AnimationTest::TestCurveInterpolation() const {
        SR_ANIMATIONS_NS::AnimationCurve curve;
        curve.keys.emplace_back(0.f, 0.f, SR_ANIMATIONS_NS::AnimationInterpolation::Constant);
        curve.keys.emplace_back(1.f, 2.f, SR_ANIMATIONS_NS::AnimationInterpolation::Linear);
        curve.keys.emplace_back(2.f, 4.f, SR_ANIMATIONS_NS::AnimationInterpolation::Cubic);
        curve.keys.emplace_back(3.f, 6.f, SR_ANIMATIONS_NS::AnimationInterpolation::Linear);

        if (!SR_EQUALS(curve.Evaluate(0.5f), 0.f) || !SR_EQUALS(curve.Evaluate(1.5f), 3.f)) {
            SR_ERROR("AnimationTest::TestCurveInterpolation() : wrong constant or linear segment!");
            return false;
        }

        /// у ключей нулевые тангенты: кривая Эрмита на четверти отрезка проходит 0.15625 его высоты
        if (!SR_EQUALS(curve.Evaluate(2.25f), 4.3125f) || !SR_EQUALS(curve.Evaluate(2.5f), 5.f)) {
            SR_ERROR("AnimationTest::TestCurveInterpolation() : wrong cubic segment!");
            return false;
        }

        if (!SR_EQUALS(curve.Evaluate(-1.f), 0.f) || !SR_EQUALS(curve.Evaluate(5.f), 6.f) || !SR_EQUALS(curve.GetDuration(), 3.f)) {
            SR_ERROR("AnimationTest::TestCurveInterpolation() : time outside of the keys must give the edge keys!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationCurve peak;
        peak.keys.emplace_back(0.f, 0.f, SR_ANIMATIONS_NS::AnimationInterpolation::Auto);
        peak.keys.emplace_back(1.f, 1.f, SR_ANIMATIONS_NS::AnimationInterpolation::Auto);
        peak.keys.emplace_back(2.f, 0.f, SR_ANIMATIONS_NS::AnimationInterpolation::Auto);

        for (const float_t time : std::array<float_t, 4> { 0.25f, 0.75f, 1.25f, 1.75f }) {
            if (peak.Evaluate(time) > 1.f) {
                SR_ERROR("AnimationTest::TestCurveInterpolation() : auto tangents must not overshoot the extremum!");
                return false;
            }
        }

        if (!SR_EQUALS(SR_ANIMATIONS_NS::AnimationCurveUtils::AutoTangent(0.f, 0.f, 1.f, 1.f, 2.f, 2.f), 1.f) ||
            !SR_EQUALS(SR_ANIMATIONS_NS::AnimationCurveUtils::AutoTangent(0.f, 0.f, 1.f, 1.f, 2.f, 0.f), 0.f)
        ) {
            SR_ERROR("AnimationTest::TestCurveInterpolation() : wrong auto tangent!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestAuthoredClip() const {
        SR_ANIMATIONS_NS::AnimationClipData::Ptr pClip = new SR_ANIMATIONS_NS::AnimationClipData();

        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationBoneTrack> tracks;
        auto&& track = tracks.emplace_back();
        track.bone = "Bone";
        track.translation.keys.emplace_back(1.f, SR_MATH_NS::FVector3(2.f, 0.f, 0.f), SR_ANIMATIONS_NS::AnimationInterpolation::Linear);
        track.translation.keys.emplace_back(0.f, SR_MATH_NS::FVector3(0.f, 0.f, 0.f), SR_ANIMATIONS_NS::AnimationInterpolation::Cubic);
        track.rotation.keys.emplace_back(0.f, SR_MATH_NS::Quaternion::Identity(), SR_ANIMATIONS_NS::AnimationInterpolation::Constant);
        track.rotation.keys.emplace_back(1.f, SR_MATH_NS::Quaternion::AngleAxis(90.f, SR_MATH_NS::FVector3(0.f, 1.f, 0.f)), SR_ANIMATIONS_NS::AnimationInterpolation::Linear);

        pClip->SetBoneTracks(std::move(tracks));
        pClip->SetSource(SR_ANIMATIONS_NS::AnimationClipSource::Authored);

        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationPropertyCurve> curves;
        curves.emplace_back().curve.keys.emplace_back(3.f, 1.f, SR_ANIMATIONS_NS::AnimationInterpolation::Linear);
        pClip->SetPropertyCurves(std::move(curves));

        auto&& pChannels = pClip->GetChannels(nullptr);
        if (!pChannels || pChannels->size() != 2) {
            SR_ERROR("AnimationTest::TestAuthoredClip() : authored tracks must give a channel per curve!");
            return false;
        }

        auto&& translation = (*pChannels)[0];
        auto&& rotation = (*pChannels)[1];
        if (translation.GetType() != SR_ANIMATIONS_NS::AnimationChannelType::Translation || !translation.HasBoneIndex() || translation.GetChannelName() != "Bone" ||
            rotation.GetType() != SR_ANIMATIONS_NS::AnimationChannelType::Rotation
        ) {
            SR_ERROR("AnimationTest::TestAuthoredClip() : wrong channels of the authored track!");
            return false;
        }

        uint32_t hint = 0;
        if (!SR_EQUALS(translation.SampleVector(0.25f, hint).x, 0.3125f) || !SR_EQUALS(translation.SampleVector(1.f, hint).x, 2.f)) {
            SR_ERROR("AnimationTest::TestAuthoredClip() : keys must be sorted and sampled with their interpolation!");
            return false;
        }

        if (!rotation.SampleRotation(0.5f, hint).IsEquals(SR_MATH_NS::Quaternion::Identity(), 1e-5f)) {
            SR_ERROR("AnimationTest::TestAuthoredClip() : constant rotation segment must keep the key!");
            return false;
        }

        if (!SR_EQUALS(pClip->GetCurvesDuration(), 3.f)) {
            SR_ERROR("AnimationTest::TestAuthoredClip() : property curves must extend the clip duration!");
            return false;
        }

        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationVectorKey> keys;
        for (uint32_t i = 0; i <= 10; ++i) {
            const float_t time = static_cast<float_t>(i) * 0.1f;
            keys.emplace_back(time, SR_MATH_NS::FVector3(time < 0.5f ? time : 1.f - time, 0.f, 0.f), SR_ANIMATIONS_NS::AnimationInterpolation::Linear);
        }

        SR_ANIMATIONS_NS::AnimationCurveUtils::ReduceLinear(keys, 1e-4f);
        if (keys.size() != 3 || !SR_EQUALS(keys[1].time, 0.5f)) {
            SR_ERROR("AnimationTest::TestAuthoredClip() : linear reduction must keep only the edges and the break!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestClipEvents() const {
        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationClipEvent> events;
        for (const float_t time : std::array<float_t, 3> { 0.f, 0.5f, 1.f }) {
            auto&& event = events.emplace_back();
            event.time = time;
            event.name = "Step";
        }

        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationEvent> output;
        auto&& collect = [&](float_t from, float_t delta, bool isLooping, float_t weight) {
            output.clear();
            SR_ANIMATIONS_NS::AnimationClipEventsUtils::Collect(events, from, delta, 1.f, isLooping, weight, output);
            return static_cast<uint32_t>(output.size());
        };

        if (collect(0.f, 0.25f, true, 1.f) != 1 || collect(0.25f, 0.25f, true, 1.f) != 0 || collect(0.25f, 0.3f, true, 1.f) != 1 || collect(0.f, 0.5f, true, 1.f) != 1) {
            SR_ERROR("AnimationTest::TestClipEvents() : event must fire once at the start of its interval!");
            return false;
        }

        if (collect(0.9f, 0.2f, true, 1.f) != 2) {
            SR_ERROR("AnimationTest::TestClipEvents() : events at the end and at the start of the loop must fire on wrap!");
            return false;
        }

        if (collect(0.9f, 0.2f, false, 1.f) != 1 || collect(1.f, 0.2f, false, 1.f) != 0) {
            SR_ERROR("AnimationTest::TestClipEvents() : once clip must fire the last event once!");
            return false;
        }

        if (collect(0.6f, -0.2f, true, 1.f) != 1 || collect(0.6f, 5.f, true, 1.f) != 3) {
            SR_ERROR("AnimationTest::TestClipEvents() : wrong events of reverse or long playback!");
            return false;
        }

        if (collect(0.5f, -0.5f, true, 1.f) != 1 || collect(0.f, -0.2f, true, 1.f) != 1) {
            SR_ERROR("AnimationTest::TestClipEvents() : reverse step stopping exactly at 0 must fire the event at 0 once!");
            return false;
        }

        events[1].minWeight = 0.5f;
        if (collect(0.4f, 0.2f, true, 0.3f) != 0 || collect(0.4f, 0.2f, true, 0.6f) != 1 || collect(0.f, 0.25f, true, 0.f) != 0) {
            SR_ERROR("AnimationTest::TestClipEvents() : event must not fire below its weight!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSyncMarkers() const {
        auto&& makeMarkers = [](std::span<const float_t> times, std::span<const char* const> names) {
            SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationSyncMarker> markers;
            for (uint32_t i = 0; i < times.size(); ++i) {
                auto&& marker = markers.emplace_back();
                marker.time = times[i];
                marker.name = names[i];
            }
            return markers;
        };

        SR_ANIMATIONS_NS::AnimationSyncTrack walk;
        walk.Build(makeMarkers(std::array<float_t, 2> { 0.5f, 0.f }, std::array<const char*, 2> { "Right", "Left" }), 1.f);

        SR_ANIMATIONS_NS::AnimationSyncTrack run;
        run.Build(makeMarkers(std::array<float_t, 4> { 0.f, 0.5f, 1.f, 1.5f }, std::array<const char*, 4> { "Left", "Right", "Left", "Right" }), 2.f);

        auto&& position = walk.GetPosition(0.25f);
        if (position.previous != "Left" || position.next != "Right" || !SR_EQUALS(position.fraction, 0.5f)) {
            SR_ERROR("AnimationTest::TestSyncMarkers() : wrong position between markers!");
            return false;
        }

        float_t phase = 0.f;
        if (!run.FindPhase(position, 0.6f, phase) || !SR_EQUALS(phase, 0.625f) || !run.FindPhase(position, 0.05f, phase) || !SR_EQUALS(phase, 0.125f)) {
            SR_ERROR("AnimationTest::TestSyncMarkers() : follower must take the nearest matching interval!");
            return false;
        }

        auto&& wrapped = walk.GetPosition(0.75f);
        if (wrapped.previous != "Right" || wrapped.next != "Left" || !run.FindPhase(wrapped, 0.9f, phase) || !SR_EQUALS(phase, 0.875f)) {
            SR_ERROR("AnimationTest::TestSyncMarkers() : wrong interval through the end of the loop!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationSyncPosition unknown;
        unknown.previous = "Jump";
        unknown.next = "Land";
        if (run.FindPhase(unknown, 0.f, phase) || run.FindPhase(SR_ANIMATIONS_NS::AnimationSyncPosition(), 0.f, phase)) {
            SR_ERROR("AnimationTest::TestSyncMarkers() : position without matching markers must not be found!");
            return false;
        }

        if (!SR_EQUALS(SR_ANIMATIONS_NS::AnimationClipEventsUtils::PhaseDelta(0.9f, 0.1f, 1.f), 0.2f) ||
            !SR_EQUALS(SR_ANIMATIONS_NS::AnimationClipEventsUtils::PhaseDelta(0.1f, 0.9f, 0.f), -0.2f)
        ) {
            SR_ERROR("AnimationTest::TestSyncMarkers() : wrong phase delta!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestRootMotion() const {
        SR_ANIMATIONS_NS::KeysPool pool(4);

        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationChannel> channels;
        channels.resize(2);

        auto&& translationKeys = pool.AllocateUnionKeys(2);
        translationKeys[0].time = 0.f;
        translationKeys[0].data.translation = SR_MATH_NS::FVector3(0.f, 0.f, 0.f);
        translationKeys[1].time = 1.f;
        translationKeys[1].data.translation = SR_MATH_NS::FVector3(2.f, 2.f, 1.f);
        channels[0].SetKeys(translationKeys);
        channels[0].SetType(SR_ANIMATIONS_NS::AnimationChannelType::Translation);

        auto&& rotationKeys = pool.AllocateUnionKeys(2);
        rotationKeys[0].time = 0.f;
        rotationKeys[0].data.rotation = SR_MATH_NS::Quaternion::Identity();
        rotationKeys[1].time = 1.f;
        rotationKeys[1].data.rotation = SR_MATH_NS::Quaternion::AngleAxis(90.f, SR_MATH_NS::FVector3(0.f, 1.f, 0.f));
        channels[1].SetKeys(rotationKeys);
        channels[1].SetType(SR_ANIMATIONS_NS::AnimationChannelType::Rotation);

        const SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationRootMotionParent> parents;

        SR_ANIMATIONS_NS::AnimationRootMotionBinding horizontal;
        horizontal.Build(SR_ANIMATIONS_NS::AnimationRootMotionMode::Horizontal, false, 1, 0, SR_ID_INVALID,
            SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity(), parents, channels);

        const SR_MATH_NS::FVector3 expected(1.f, 0.f, 0.5f);
        if (!horizontal.Extract(channels, 0.f, 0.5f, 1.f, true).translation.IsEquals(expected, 1e-5f) ||
            !horizontal.Extract(channels, 0.75f, 0.5f, 1.f, true).translation.IsEquals(expected, 1e-5f)
        ) {
            SR_ERROR("AnimationTest::TestRootMotion() : wrong horizontal motion of the bone, including the loop wrap!");
            return false;
        }

        if (!horizontal.Extract(channels, 0.75f, 0.5f, 1.f, false).translation.IsEquals(SR_MATH_NS::FVector3(0.5f, 0.f, 0.25f), 1e-5f)) {
            SR_ERROR("AnimationTest::TestRootMotion() : once clip must stop the motion at its end!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationPose pose;
        pose.SetBonesCount(2);
        pose.GetTranslations()[1] = SR_MATH_NS::FVector3(1.f, 1.f, 0.5f);
        horizontal.Remove(pose);

        if (!pose.GetTranslations()[1].IsEquals(SR_MATH_NS::FVector3(0.f, 1.f, 0.f), 1e-5f)) {
            SR_ERROR("AnimationTest::TestRootMotion() : extracted motion must be removed from the bone keeping the vertical axis!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationRootMotionBinding rotation;
        rotation.Build(SR_ANIMATIONS_NS::AnimationRootMotionMode::None, true, 1, 0, 1,
            SR_MATH_NS::FVector3::Zero(), SR_MATH_NS::Quaternion::Identity(), parents, channels);

        auto&& motion = rotation.Extract(channels, 0.f, 1.f, 1.f, false);
        if (!motion.rotation.IsEquals(SR_MATH_NS::Quaternion::AngleAxis(90.f, SR_MATH_NS::FVector3(0.f, 1.f, 0.f)), 1e-4f) ||
            !motion.translation.IsEquals(SR_MATH_NS::FVector3::Zero(), 1e-5f)
        ) {
            SR_ERROR("AnimationTest::TestRootMotion() : wrong extracted rotation!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestPoseCurves() const {
        SR_ANIMATIONS_NS::AnimationPose first;
        first.SetBonesCount(1);
        first.SetCurvesCount(1);

        SR_ANIMATIONS_NS::AnimationPose second;
        second.SetBonesCount(1);
        second.SetCurvesCount(1);
        second.SetCurve(0, 4.f, 1.f);

        SR_ANIMATIONS_NS::AnimationRootMotion motion;
        motion.translation = SR_MATH_NS::FVector3(4.f, 0.f, 0.f);
        second.SetRootMotion(motion);

        first.BlendTo(second, 0.25f, SR_ANIMATIONS_NS::QuaternionBlendMode::Nlerp);
        if (!SR_EQUALS(first.GetCurveValues()[0], 1.f) || !SR_EQUALS(first.GetCurveWeights()[0], 0.25f) || !SR_EQUALS(first.GetRootMotion().translation.x, 1.f)) {
            SR_ERROR("AnimationTest::TestPoseCurves() : property values and root motion must blend with the bones!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationPose masked;
        masked.SetBonesCount(1);
        masked.SetCurvesCount(1);
        masked.SetCurve(0, 2.f, 1.f);

        SR_ANIMATIONS_NS::AnimationPose layer;
        layer.SetBonesCount(1);
        layer.SetCurvesCount(1);

        const SR_UTILS_NS::Vector<float_t> boneWeights = { 0.f };
        masked.BlendTo(layer, 1.f, boneWeights, SR_ANIMATIONS_NS::QuaternionBlendMode::Nlerp);
        if (!SR_EQUALS(masked.GetCurveValues()[0], 2.f)) {
            SR_ERROR("AnimationTest::TestPoseCurves() : layer without the property must not override it!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationPose copy;
        copy.CopyFrom(second);
        if (copy.GetCurvesCount() != 1 || !SR_EQUALS(copy.GetCurveValues()[0], 4.f) || !SR_EQUALS(copy.GetRootMotion().translation.x, 4.f)) {
            SR_ERROR("AnimationTest::TestPoseCurves() : copy must keep the properties and root motion!");
            return false;
        }

        copy.MakeAdditive(first);
        if (!SR_EQUALS(copy.GetCurveValues()[0], 3.f) || !copy.GetRootMotion().IsIdentity()) {
            SR_ERROR("AnimationTest::TestPoseCurves() : additive pose must keep the property difference without root motion!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestPropertyAccess() const {
        SR_ANIMATIONS_NS::AnimationClipData::Ptr pClip = new SR_ANIMATIONS_NS::AnimationClipData();

        const std::array<SR_UTILS_NS::StringAtom, 1> speedPath = { "speed" };
        float_t value = 0.f;

        if (!SR_ANIMATIONS_NS::AnimationPropertyAccess::Read(*pClip, speedPath, value) || !SR_EQUALS(value, 1.f) ||
            !SR_ANIMATIONS_NS::AnimationPropertyAccess::Write(*pClip, speedPath, 2.5f) || !SR_EQUALS(pClip->GetSpeed(), 2.5f)
        ) {
            SR_ERROR("AnimationTest::TestPropertyAccess() : float property is not written through reflection!");
            return false;
        }

        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationNoneState> pState = SRNew<SR_ANIMATIONS_NS::AnimationNoneState>();

        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> fieldPath;
        SR_ANIMATIONS_NS::AnimationPropertyAccess::SplitPath("editorPosition.y", '.', fieldPath);

        if (fieldPath.size() != 2 || !SR_ANIMATIONS_NS::AnimationPropertyAccess::Write(*pState, fieldPath, 3.f) ||
            !SR_EQUALS(pState->GetEditorPosition().y, 3.f) || !SR_EQUALS(pState->GetEditorPosition().x, 0.f)
        ) {
            SR_ERROR("AnimationTest::TestPropertyAccess() : vector field is not written through reflection!");
            return false;
        }

        const std::array<SR_UTILS_NS::StringAtom, 1> boolPath = { "resetOnPlay" };
        if (!SR_ANIMATIONS_NS::AnimationPropertyAccess::Write(*pState, boolPath, 0.75f) || !pState->IsResetOnPlay()) {
            SR_ERROR("AnimationTest::TestPropertyAccess() : bool property must be written as value >= 0.5!");
            return false;
        }

        const std::array<SR_UTILS_NS::StringAtom, 2> wrongPath = { "editorPosition", "q" };
        if (SR_ANIMATIONS_NS::AnimationPropertyAccess::Write(*pState, wrongPath, 1.f) || SR_ANIMATIONS_NS::AnimationPropertyAccess::Read(*pState, std::array<SR_UTILS_NS::StringAtom, 1> { "missing" }, value)) {
            SR_ERROR("AnimationTest::TestPropertyAccess() : unknown property or field must not be accessed!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestPropertyBindings() const {
        auto&& pScene = SceneDirtyTest::CreateScene();
        auto&& pRoot = pScene->InstanceGameObject("Root");
        auto&& pChild = pRoot->CreateChild("Child");

        SR_ANIMATIONS_NS::AnimationPropertyCurve curve;
        curve.path = "Child";
        curve.component = "Transform";
        curve.property = "translation.x";

        SR_ANIMATIONS_NS::AnimationPropertyBindings bindings;
        bindings.SetRoot(pRoot.Get());

        SR_ANIMATIONS_NS::AnimationPose pose;
        const uint32_t index = bindings.Register(curve);
        pose.SetCurvesCount(bindings.GetCount());

        auto&& apply = [&](float_t value, float_t weight) {
            pose.SetCurve(index, value, weight);
            bindings.Apply(pose);
            return pChild->GetTransform()->GetTranslation().x;
        };

        bool success = true;

        if (index != 0 || !SR_EQUALS(apply(5.f, 1.f), 5.f) || !SR_EQUALS(apply(6.f, 1.f), 6.f)) {
            SR_ERROR("AnimationTest::TestPropertyBindings() : cached binding does not write the property!");
            success = false;
        }

        pChild->SetName("Renamed");
        {
            SR_UTILS_NS::DebugExpectedErrorsScope expectedErrors;
            if (!SR_EQUALS(apply(7.f, 1.f), 6.f)) {
                SR_ERROR("AnimationTest::TestPropertyBindings() : binding must be resolved again after the hierarchy change!");
                success = false;
            }
        }

        pChild->SetName("Child");
        if (!SR_EQUALS(apply(8.f, 1.f), 8.f) || !SR_EQUALS(apply(8.f, 0.f), 0.f)) {
            SR_ERROR("AnimationTest::TestPropertyBindings() : restored object must be bound again and get its value before the animation back!");
            success = false;
        }

        bindings.SetRoot(nullptr);
        SceneDirtyTest::DestroyScene(pScene);

        return success;
    }

    bool AnimationTest::TestAnimatorClipControl() const {
        auto&& pScene = SceneDirtyTest::CreateScene();
        auto&& pRoot = pScene->InstanceGameObject("Root");
        auto&& pChild = pRoot->CreateChild("Child");

        auto&& pClip = new SR_ANIMATIONS_NS::AnimationClipData();
        pClip->SetSource(SR_ANIMATIONS_NS::AnimationClipSource::Authored);

        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationPropertyCurve> curves;
        auto&& curve = curves.emplace_back();
        curve.path = "Child";
        curve.component = "Transform";
        curve.property = "translation.x";
        curve.curve.keys.emplace_back(0.f, 0.f, SR_ANIMATIONS_NS::AnimationInterpolation::Linear);
        curve.curve.keys.emplace_back(1.f, 10.f, SR_ANIMATIONS_NS::AnimationInterpolation::Linear);
        pClip->SetPropertyCurves(std::move(curves));

        SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationClipEvent> events;
        auto&& event = events.emplace_back();
        event.time = 0.5f;
        event.name = "Half";
        event.payload = "Payload";
        pClip->SetEvents(std::move(events));

        auto&& pAnimator = pRoot->AddComponent<SR_ANIMATIONS_NS::Animator>();
        if (!pAnimator) {
            SR_ERROR("AnimationTest::TestAnimatorClipControl() : failed to add an animator!");
            SceneDirtyTest::DestroyScene(pScene);
            return false;
        }

        pAnimator->GetClipSlot().SetEmbedded(SR_UTILS_NS::AssetData::Ptr(pClip));
        pAnimator->SetQueueEvents(true);

        auto&& isNear = [](float_t value, float_t expected) {
            return SR_ABS(value - expected) < 1e-3f;
        };

        auto&& update = [&](float_t dt) {
            pAnimator->Update(dt);
            return pChild->GetTransform()->GetTranslation().x;
        };

        bool success = true;

        if (!pAnimator->SetClipNormalizedTime(0.25f) || !isNear(pAnimator->GetClipNormalizedTime(), 0.25f) || !isNear(update(0.1f), 3.5f)) {
            SR_ERROR("AnimationTest::TestAnimatorClipControl() : time set before the clip is compiled must apply on the first update!");
            success = false;
        }

        if (!pAnimator->SetClipNormalizedTime(0.4f) || !isNear(update(0.2f), 6.f) || pAnimator->GetQueuedEventsCount() != 1 ||
            pAnimator->GetQueuedEventName(0) != SR_UTILS_NS::StringAtom("Half") || pAnimator->GetQueuedEventPayload(0) != SR_UTILS_NS::StringAtom("Payload")
        ) {
            SR_ERROR("AnimationTest::TestAnimatorClipControl() : clip must continue from the set time and queue its events!");
            success = false;
        }

        pAnimator->ClearQueuedEvents();
        if (!pAnimator->SetClipNormalizedTime(0.1f) || !isNear(update(0.1f), 2.f) || pAnimator->GetQueuedEventsCount() != 0) {
            SR_ERROR("AnimationTest::TestAnimatorClipControl() : jump of the clip time must not fire events of the skipped interval!");
            success = false;
        }

        if (!isNear(pAnimator->GetClipNormalizedTime(), 0.2f)) {
            SR_ERROR("AnimationTest::TestAnimatorClipControl() : wrong normalized time of the clip!");
            success = false;
        }

        SceneDirtyTest::DestroyScene(pScene);

        return success;
    }

    uint32_t AnimationTest::AddNativeNode(SR_FLUX_NS::FluxGraph& graph, const SR_FLUX_NS::FluxNativeNode::Ptr& pNode) {
        SR_FLUX_NS::FluxGraphNode node;
        node.SetType(SR_FLUX_NS::FluxGraphNodeType::Native);
        node.SetNative(pNode);
        return graph.AddNode(node);
    }

    void AnimationTest::LinkNodes(SR_FLUX_NS::FluxGraph& graph, uint32_t sourceNode, uint32_t targetNode, uint32_t targetPin) {
        SR_FLUX_NS::FluxGraphLink link;
        link.SetSourceNode(sourceNode);
        link.SetTargetNode(targetNode);
        link.SetTargetPin(targetPin);
        graph.AddLink(link);
    }

    uint32_t AnimationTest::FindOutputNode(const SR_FLUX_NS::FluxGraph& graph) {
        for (auto&& node : graph.GetNodes()) {
            if (dynamic_cast<const SR_ANIMATIONS_NS::AnimationOutputNode*>(node.GetNative().Get())) {
                return node.GetId();
            }
        }
        return SR_ID_INVALID;
    }

    bool AnimationTest::TestSubGraph() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pSubGraphNode = new SR_ANIMATIONS_NS::AnimationSubGraphNode();
        const uint32_t subGraph = pGraph->AddNode(pSubGraphNode);
        pGraph->Link(pGraph->AddNode(new AnimationTestValueNode(4.f)), subGraph, 0);
        pGraph->Link(subGraph, pGraph->FindOutputNode(), 0);

        auto&& nested = *pSubGraphNode->GetSubGraph();
        auto&& pInputPose = new SR_ANIMATIONS_NS::AnimationInputPoseNode();
        pInputPose->SetIndex(0);

        const uint32_t blend = AddNativeNode(nested, new SR_ANIMATIONS_NS::AnimationBlendNode());
        LinkNodes(nested, AddNativeNode(nested, pInputPose), blend, 0);
        LinkNodes(nested, AddNativeNode(nested, new AnimationTestValueNode(8.f)), blend, 1);
        LinkNodes(nested, blend, FindOutputNode(nested), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(6.f)) {
            SR_ERROR("AnimationTest::TestSubGraph() : nested graph must blend the node input with its own pose!");
            return false;
        }

        auto&& pGraphState = SRNew<SR_ANIMATIONS_NS::AnimationGraphState>();
        auto&& stateGraph = *pGraphState->GetSubGraph();
        LinkNodes(stateGraph, AddNativeNode(stateGraph, new SR_ANIMATIONS_NS::AnimationInputPoseNode()), FindOutputNode(stateGraph), 0);

        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        pMachine->AddTransition(pMachine->GetEntryPoint(), pMachine->AddState(pGraphState));

        auto&& pRuntime = pMachine->CreateRuntime(true);
        test.Run(*pMachine, *pRuntime, 1);

        if (!test.IsValue(0.f)) {
            SR_ERROR("AnimationTest::TestSubGraph() : Input Pose outside of a Sub-graph node must give no pose!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationGraph::Ptr pSavedGraph = new SR_ANIMATIONS_NS::AnimationGraph();
        auto&& pSavedSubGraph = new SR_ANIMATIONS_NS::AnimationSubGraphNode();
        const uint32_t savedSubGraph = pSavedGraph->AddNode(pSavedSubGraph);
        pSavedGraph->Link(pSavedGraph->AddNode(new SR_ANIMATIONS_NS::AnimationReferencePoseNode()), savedSubGraph, 0);
        pSavedGraph->Link(savedSubGraph, pSavedGraph->FindOutputNode(), 0);

        auto&& savedNested = *pSavedSubGraph->GetSubGraph();
        LinkNodes(savedNested, AddNativeNode(savedNested, new SR_ANIMATIONS_NS::AnimationInputPoseNode()), FindOutputNode(savedNested), 0);

        static constexpr auto GRAPH_ID = SR_UTILS_NS::SerializationId::Create("graph");

        SR_UTILS_NS::SRASerializer serializer;
        SR_UTILS_NS::Serialization::Save(serializer, *pSavedGraph, GRAPH_ID);

        SR_UTILS_NS::SRADeserializer deserializer;
        if (!deserializer.LoadFromString(serializer.ToString())) {
            SR_ERROR("AnimationTest::TestSubGraph() : failed to parse saved graph!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationGraph::Ptr pLoaded = new SR_ANIMATIONS_NS::AnimationGraph();
        SR_UTILS_NS::Serialization::Load(deserializer, *pLoaded, GRAPH_ID);

        test.referencePose.GetTranslations()[0] = SR_MATH_NS::FVector3(5.f, 0.f, 0.f);
        SR_ANIMATIONS_NS::AnimationGraphInstance loadedInstance(pLoaded);

        if (!RunPoseGraph(loadedInstance, *pLoaded, test, 1) || !test.IsValue(5.f)) {
            SR_ERROR("AnimationTest::TestSubGraph() : nested graph of the loaded node must pass its input through!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestGraphState() const {
        auto&& pGraphState = SRNew<SR_ANIMATIONS_NS::AnimationGraphState>();
        auto&& stateGraph = *pGraphState->GetSubGraph();

        auto&& pBlend = new SR_ANIMATIONS_NS::AnimationBlendNode();
        pBlend->SetAlpha(0.25f);

        const uint32_t blend = AddNativeNode(stateGraph, pBlend);
        LinkNodes(stateGraph, AddNativeNode(stateGraph, new AnimationTestValueNode(2.f)), blend, 0);
        LinkNodes(stateGraph, AddNativeNode(stateGraph, new AnimationTestValueNode(6.f)), blend, 1);

        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        pMachine->AddTransition(pMachine->GetEntryPoint(), pMachine->AddState(pGraphState));

        AnimationTestMachine test;
        auto&& pRuntime = pMachine->CreateRuntime(true);
        test.Run(*pMachine, *pRuntime, 2);

        if (!test.IsValue(0.f)) {
            SR_ERROR("AnimationTest::TestGraphState() : graph state without a linked output must leave the reference pose!");
            return false;
        }

        LinkNodes(stateGraph, blend, FindOutputNode(stateGraph), 0);
        test.Run(*pMachine, *pRuntime, 1);

        if (!test.IsValue(3.f)) {
            SR_ERROR("AnimationTest::TestGraphState() : changed state graph must be rebuilt in the running instance!");
            return false;
        }

        return true;
    }

    void AnimationTest::BuildTestHierarchy(SR_ANIMATIONS_NS::AnimationBoneHierarchy& hierarchy) {
        hierarchy.Clear();
        hierarchy.AddBone("root", SR_UINT16_MAX);
        hierarchy.AddBone("spine", 0);
        hierarchy.AddBone("arm", 1);
        hierarchy.AddBone("hand", 2);
        hierarchy.AddBone("leg", 0);
    }

    bool AnimationTest::IsBonesTranslation(const SR_ANIMATIONS_NS::AnimationPose& pose, std::span<const float_t> x) {
        if (pose.GetBonesCount() != x.size()) {
            return false;
        }
        for (uint32_t i = 0; i < x.size(); ++i) {
            if (!SR_EQUALS(pose.GetTranslations()[i].x, x[i])) {
                return false;
            }
        }
        return true;
    }

    bool AnimationTest::TestBoneMask() const {
        SR_ANIMATIONS_NS::AnimationBoneHierarchy hierarchy;
        BuildTestHierarchy(hierarchy);

        auto&& isWeights = [](const SR_UTILS_NS::Vector<float_t>& weights, std::span<const float_t> expected) {
            if (weights.size() != expected.size()) {
                return false;
            }
            for (uint32_t i = 0; i < expected.size(); ++i) {
                if (!SR_EQUALS(weights[i], expected[i])) {
                    return false;
                }
            }
            return true;
        };

        SR_ANIMATIONS_NS::AnimationBoneMask mask;
        auto&& spine = mask.branches.emplace_back();
        spine.bone = "spine";

        SR_UTILS_NS::Vector<float_t> weights;

        mask.Build(hierarchy, nullptr, weights);
        if (!isWeights(weights, std::array<float_t, 5> { 0.f, 1.f, 1.f, 1.f, 0.f })) {
            SR_ERROR("AnimationTest::TestBoneMask() : branch must include the bone and all its children!");
            return false;
        }

        mask.branches[0].blendDepth = 2;
        mask.Build(hierarchy, nullptr, weights);
        if (!isWeights(weights, std::array<float_t, 5> { 0.f, 0.5f, 1.f, 1.f, 0.f })) {
            SR_ERROR("AnimationTest::TestBoneMask() : blend depth must ramp the weight down the branch!");
            return false;
        }

        mask.branches[0].blendDepth = 0;
        auto&& arm = mask.branches.emplace_back();
        arm.bone = "arm";
        arm.blendDepth = -1;

        mask.Build(hierarchy, nullptr, weights);
        if (!isWeights(weights, std::array<float_t, 5> { 0.f, 1.f, 0.f, 0.f, 0.f })) {
            SR_ERROR("AnimationTest::TestBoneMask() : negative blend depth must exclude the branch!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestLayeredBlend() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pLayered = new SR_ANIMATIONS_NS::AnimationLayeredBlendNode();
        auto&& mask = pLayered->GetLayers().emplace_back();
        mask.branches.emplace_back().bone = "spine";

        const uint32_t layered = pGraph->AddNode(pLayered);
        pGraph->Link(pGraph->AddNode(new AnimationTestValueNode(1.f)), layered, 0);
        pGraph->Link(pGraph->AddNode(new AnimationTestValueNode(5.f)), layered, 1);
        pGraph->Link(layered, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationBoneHierarchy hierarchy;
        BuildTestHierarchy(hierarchy);
        test.referencePose.SetBonesCount(hierarchy.GetBonesCount());
        test.context.pBoneHierarchy = &hierarchy;

        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !IsBonesTranslation(test.pose, std::array<float_t, 5> { 1.f, 5.f, 5.f, 5.f, 1.f })) {
            SR_ERROR("AnimationTest::TestLayeredBlend() : layer must replace only the bones of its mask!");
            return false;
        }

        LinkPins(*pGraph, AddFloatConstant(*pGraph, 0.5f), 0, layered, 2);
        SR_ANIMATIONS_NS::AnimationGraphInstance weightedInstance(pGraph);

        if (!RunPoseGraph(weightedInstance, *pGraph, test, 1) ||!IsBonesTranslation(test.pose, std::array<float_t, 5> { 1.f, 3.f, 3.f, 3.f, 1.f })) {
            SR_ERROR("AnimationTest::TestLayeredBlend() : layer weight must blend the masked bones!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestAdditive() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pApply = new SR_ANIMATIONS_NS::AnimationApplyAdditiveNode();
        pApply->SetAlpha(0.5f);

        const uint32_t make = pGraph->AddNode(new SR_ANIMATIONS_NS::AnimationMakeAdditiveNode());
        const uint32_t apply = pGraph->AddNode(pApply);
        pGraph->Link(pGraph->AddNode(new AnimationTestValueNode(2.f)), make, 0);
        pGraph->Link(pGraph->AddNode(new AnimationTestValueNode(5.f)), make, 1);
        pGraph->Link(pGraph->AddNode(new AnimationTestValueNode(1.f)), apply, 0);
        pGraph->Link(make, apply, 1);
        pGraph->Link(apply, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(2.5f)) {
            SR_ERROR("AnimationTest::TestAdditive() : base must get the difference of target and base multiplied by alpha!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationGraph::Ptr pReferenceGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        const uint32_t referenceMake = pReferenceGraph->AddNode(new SR_ANIMATIONS_NS::AnimationMakeAdditiveNode());
        const uint32_t referenceApply = pReferenceGraph->AddNode(new SR_ANIMATIONS_NS::AnimationApplyAdditiveNode());
        pReferenceGraph->Link(pReferenceGraph->AddNode(new AnimationTestValueNode(5.f)), referenceMake, 1);
        pReferenceGraph->Link(pReferenceGraph->AddNode(new SR_ANIMATIONS_NS::AnimationReferencePoseNode()), referenceApply, 0);
        pReferenceGraph->Link(referenceMake, referenceApply, 1);
        pReferenceGraph->Link(referenceApply, pReferenceGraph->FindOutputNode(), 0);

        test.referencePose.GetTranslations()[0] = SR_MATH_NS::FVector3(3.f, 0.f, 0.f);
        SR_ANIMATIONS_NS::AnimationGraphInstance referenceInstance(pReferenceGraph);

        if (!RunPoseGraph(referenceInstance, *pReferenceGraph, test, 1) || !test.IsValue(5.f)) {
            SR_ERROR("AnimationTest::TestAdditive() : additive without base must be relative to the reference pose!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestBlendSpaceWeights() const {
        auto&& makeSamples = [](std::span<const SR_MATH_NS::FVector2> positions) {
            SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationBlendSample> samples;
            for (auto&& position : positions) {
                samples.emplace_back().position = position;
            }
            return samples;
        };

        auto&& isWeights = [](const SR_UTILS_NS::Vector<float_t>& weights, std::span<const float_t> expected) {
            if (weights.size() != expected.size()) {
                return false;
            }
            for (uint32_t i = 0; i < expected.size(); ++i) {
                if (!SR_EQUALS(weights[i], expected[i])) {
                    return false;
                }
            }
            return true;
        };

        const std::array<SR_MATH_NS::FVector2, 3> line = { SR_MATH_NS::FVector2(3.f, 0.f), SR_MATH_NS::FVector2(0.f, 0.f), SR_MATH_NS::FVector2(1.f, 0.f) };
        auto&& lineSamples = makeSamples(line);
        const SR_UTILS_NS::Vector<uint32_t> order = { 1, 2, 0 };
        SR_UTILS_NS::Vector<float_t> weights;

        SR_ANIMATIONS_NS::AnimationBlendSpaceNode::ComputeWeights1D(lineSamples, order, 2.f, weights);
        if (!isWeights(weights, std::array<float_t, 3> { 0.5f, 0.f, 0.5f })) {
            SR_ERROR("AnimationTest::TestBlendSpaceWeights() : wrong 1D weights between samples!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationBlendSpaceNode::ComputeWeights1D(lineSamples, order, -1.f, weights);
        if (!isWeights(weights, std::array<float_t, 3> { 0.f, 1.f, 0.f })) {
            SR_ERROR("AnimationTest::TestBlendSpaceWeights() : 1D value before the first sample must give the first sample!");
            return false;
        }

        const std::array<SR_MATH_NS::FVector2, 4> square = {
            SR_MATH_NS::FVector2(0.f, 0.f), SR_MATH_NS::FVector2(1.f, 0.f), SR_MATH_NS::FVector2(0.f, 1.f), SR_MATH_NS::FVector2(1.f, 1.f)
        };
        auto&& squareSamples = makeSamples(square);

        SR_ANIMATIONS_NS::AnimationBlendSpaceNode::ComputeWeights2D(squareSamples, SR_MATH_NS::FVector2(0.5f, 0.5f), weights);
        if (!isWeights(weights, std::array<float_t, 4> { 0.25f, 0.25f, 0.25f, 0.25f })) {
            SR_ERROR("AnimationTest::TestBlendSpaceWeights() : center of the square must give equal 2D weights!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationBlendSpaceNode::ComputeWeights2D(squareSamples, SR_MATH_NS::FVector2(1.f, 0.f), weights);
        if (!isWeights(weights, std::array<float_t, 4> { 0.f, 1.f, 0.f, 0.f })) {
            SR_ERROR("AnimationTest::TestBlendSpaceWeights() : point of a sample must give only this sample!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSyncGroup() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pBlend = new SR_ANIMATIONS_NS::AnimationBlendNode();
        pBlend->SetAlpha(0.25f);

        const uint32_t blend = pGraph->AddNode(pBlend);
        pGraph->Link(pGraph->AddNode(new AnimationTestPhaseNode(1.f, "Locomotion")), blend, 0);
        pGraph->Link(pGraph->AddNode(new AnimationTestPhaseNode(2.f, "Locomotion")), blend, 1);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 2) || !test.IsValue(0.25f)) {
            SR_ERROR("AnimationTest::TestSyncGroup() : both nodes must follow the leader with the biggest weight!");
            return false;
        }

        pBlend->SetAlpha(0.75f);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(0.3125f)) {
            SR_ERROR("AnimationTest::TestSyncGroup() : the new leader must continue from the synchronized time!");
            return false;
        }

        return true;
    }

    uint32_t AnimationTest::AddParameterNode(SR_ANIMATIONS_NS::AnimationGraph& graph, SR_UTILS_NS::StringAtom name, SR_ANIMATIONS_NS::AnimationParameterType type) {
        auto&& pNode = new SR_ANIMATIONS_NS::AnimationGetParameterNode();
        pNode->SetParameter(name, type);
        return graph.AddNode(pNode);
    }

    uint32_t AnimationTest::AddMathNode(SR_ANIMATIONS_NS::AnimationGraph& graph, SR_UTILS_NS::StringAtom function) {
        SR_FLUX_NS::FluxGraphNode node;
        node.SetType(SR_FLUX_NS::FluxGraphNodeType::Evaluate);
        node.SetCallable(SR_FLUX_NS::FluxCallable { "MathUtils", function });
        return graph.GetPoseGraph()->AddNode(node);
    }

    uint32_t AnimationTest::AddFloatConstant(SR_ANIMATIONS_NS::AnimationGraph& graph, float_t value) {
        SR_FLUX_NS::FluxGraphNode node;
        node.SetType(SR_FLUX_NS::FluxGraphNodeType::Constant);
        node.SetConstant(SR_UTILS_NS::Reflection::Value::Create<float_t>(float_t(value)));
        return graph.GetPoseGraph()->AddNode(node);
    }

    void AnimationTest::LinkPins(SR_ANIMATIONS_NS::AnimationGraph& graph, uint32_t sourceNode, uint32_t sourcePin, uint32_t targetNode, uint32_t targetPin) {
        SR_FLUX_NS::FluxGraphLink link;
        link.SetSourceNode(sourceNode);
        link.SetSourcePin(sourcePin);
        link.SetTargetNode(targetNode);
        link.SetTargetPin(targetPin);
        graph.GetPoseGraph()->AddLink(link);
    }

    bool AnimationTest::TestValueNodes() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        const uint32_t blend = pGraph->AddNode(new SR_ANIMATIONS_NS::AnimationBlendNode());
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("First", 2.f)), blend, 0);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("Second", 6.f)), blend, 1);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        const uint32_t multiply = AddMathNode(*pGraph, "MultiplyFloat");
        LinkPins(*pGraph, AddParameterNode(*pGraph, "Alpha", SR_ANIMATIONS_NS::AnimationParameterType::Float), 0, multiply, 0);
        LinkPins(*pGraph, AddFloatConstant(*pGraph, 0.5f), 0, multiply, 1);
        LinkPins(*pGraph, multiply, 0, blend, 2);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Alpha", SR_ANIMATIONS_NS::AnimationParameterType::Float) });
        test.parameters.SetFloat("Alpha", 0.5f);

        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(3.f)) {
            SR_ERROR("AnimationTest::TestValueNodes() : blend alpha from a parameter and a math function is wrong!");
            return false;
        }

        test.parameters.SetFloat("Alpha", 1.f);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(4.f)) {
            SR_ERROR("AnimationTest::TestValueNodes() : blend alpha must follow the parameter!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestBlendByBool() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pBlend = new SR_ANIMATIONS_NS::AnimationBlendByBoolNode();
        pBlend->SetBlendTime(0.25f);

        const uint32_t blend = pGraph->AddNode(pBlend);
        LinkPins(*pGraph, AddParameterNode(*pGraph, "Run", SR_ANIMATIONS_NS::AnimationParameterType::Bool), 0, blend, 0);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("Run", 2.f)), blend, 1);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("Walk", 6.f)), blend, 2);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Run", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(6.f)) {
            SR_ERROR("AnimationTest::TestBlendByBool() : false pose is expected!");
            return false;
        }

        test.parameters.SetBool("Run", true);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(4.f)) {
            SR_ERROR("AnimationTest::TestBlendByBool() : poses must be blended during blend time!");
            return false;
        }

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(2.f)) {
            SR_ERROR("AnimationTest::TestBlendByBool() : true pose is expected after blend time!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestBlendByInt() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pBlend = new SR_ANIMATIONS_NS::AnimationBlendByIntNode();
        pBlend->SetPoseCount(3);
        pBlend->SetBlendTime(0.f);

        const uint32_t blend = pGraph->AddNode(pBlend);
        LinkPins(*pGraph, AddParameterNode(*pGraph, "Index", SR_ANIMATIONS_NS::AnimationParameterType::Int), 0, blend, 0);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("A", 1.f)), blend, 1);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("B", 2.f)), blend, 2);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("C", 3.f)), blend, 3);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Index", SR_ANIMATIONS_NS::AnimationParameterType::Int) });

        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        const std::array<int32_t, 4> indices = { 0, 2, 1, 7 };
        const std::array<float_t, 4> expected = { 1.f, 3.f, 2.f, 3.f };

        for (uint32_t i = 0; i < indices.size(); ++i) {
            test.parameters.SetInt("Index", indices[i]);
            if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(expected[i])) {
                SR_ERROR("AnimationTest::TestBlendByInt() : wrong pose for index {}! Expected: {}", indices[i], expected[i]);
                return false;
            }
        }

        return true;
    }

    bool AnimationTest::TestInterpTo() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pInterp = new SR_ANIMATIONS_NS::AnimationInterpToNode();
        pInterp->SetSpeed(4.f);

        const uint32_t blend = pGraph->AddNode(new SR_ANIMATIONS_NS::AnimationBlendNode());
        const uint32_t interp = pGraph->AddNode(pInterp);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("First", 0.f)), blend, 0);
        pGraph->Link(AddMachineNode(*pGraph, CreateConstantMachine("Second", 8.f)), blend, 1);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);
        LinkPins(*pGraph, AddParameterNode(*pGraph, "Target", SR_ANIMATIONS_NS::AnimationParameterType::Float), 0, interp, 0);
        LinkPins(*pGraph, interp, 0, blend, 2);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Target", SR_ANIMATIONS_NS::AnimationParameterType::Float) });
        test.parameters.SetFloat("Target", 1.f);

        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(8.f)) {
            SR_ERROR("AnimationTest::TestInterpTo() : the first frame must give the target!");
            return false;
        }

        test.parameters.SetFloat("Target", 0.f);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(4.f)) {
            SR_ERROR("AnimationTest::TestInterpTo() : value must move half way at speed 4 and dt 0.125!");
            return false;
        }

        return true;
    }

    SR_ANIMATIONS_NS::AnimationStateMachine::Ptr AnimationTest::CreateConstantMachine(SR_UTILS_NS::StringAtom stateName, float_t value) {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        auto&& pState = pMachine->AddState(SRNew<AnimationTestConstantState>(value, 1.f));
        pState->SetStateName(stateName);
        pMachine->AddTransition(pMachine->GetEntryPoint(), pState);
        return pMachine;
    }

    uint32_t AnimationTest::AddMachineNode(SR_ANIMATIONS_NS::AnimationGraph& graph, const SR_ANIMATIONS_NS::AnimationStateMachine::Ptr& pMachine) {
        auto&& pNode = new SR_ANIMATIONS_NS::AnimationStateMachineNode();
        pNode->SetMachine(pMachine);
        return graph.AddNode(pNode);
    }

    bool AnimationTest::RunPoseGraph(SR_ANIMATIONS_NS::AnimationGraphInstance& instance, const SR_ANIMATIONS_NS::AnimationGraph& graph, AnimationTestMachine& test, uint32_t frames) {
        auto&& pProgram = graph.GetProgram();
        if (!pProgram) {
            return false;
        }

        for (uint32_t i = 0; i < frames; ++i) {
            ++test.context.frame;
            test.pose.CopyFrom(test.referencePose);
            test.context.pPose = nullptr;
            instance.EvaluateValues(test.context);
            instance.UpdateNode(test.context, pProgram->GetOutput(), 1.f);
            if (!instance.EvaluateNode(test.context, pProgram->GetOutput(), test.pose)) {
                return false;
            }
        }

        return true;
    }

    bool AnimationTest::TestPoseGraph() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pFirstMachine = CreateConstantMachine("First", 2.f);
        auto&& pSecondMachine = CreateConstantMachine("Second", 6.f);

        auto&& pBlend = new SR_ANIMATIONS_NS::AnimationBlendNode();
        pBlend->SetAlpha(0.25f);

        const uint32_t blend = pGraph->AddNode(pBlend);
        pGraph->Link(AddMachineNode(*pGraph, pFirstMachine), blend, 0);
        pGraph->Link(AddMachineNode(*pGraph, pSecondMachine), blend, 1);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(3.f)) {
            SR_ERROR("AnimationTest::TestPoseGraph() : wrong blended pose of two state machines!");
            return false;
        }

        pBlend->SetAlpha(0.f);

        if (!RunPoseGraph(instance, *pGraph, test, 3) || !test.IsValue(2.f)) {
            SR_ERROR("AnimationTest::TestPoseGraph() : blend with zero alpha must give the first pose!");
            return false;
        }

        auto&& pFirstRuntime = instance.FindStateMachineRuntime(pFirstMachine.Get());
        auto&& pSecondRuntime = instance.FindStateMachineRuntime(pSecondMachine.Get());
        if (!pFirstRuntime || !pSecondRuntime) {
            SR_ERROR("AnimationTest::TestPoseGraph() : state machine runtimes are not found!");
            return false;
        }

        const uint32_t firstState = pFirstMachine->FindStateIndex("First");
        const uint32_t secondState = pSecondMachine->FindStateIndex("Second");
        const float_t firstTime = pFirstRuntime->states[firstState]->GetTime();
        const float_t secondTime = pSecondRuntime->states[secondState]->GetTime();

        if (firstTime <= 0.f || !SR_EQUALS(firstTime, secondTime)) {
            SR_ERROR("AnimationTest::TestPoseGraph() : input with zero weight must keep its time! First: {}, second: {}", firstTime, secondTime);
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSharedPoseNode() const {
        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();

        auto&& pMachine = CreateConstantMachine("First", 2.f);
        auto&& pSecond = pMachine->AddState(SRNew<AnimationTestConstantState>(6.f, 1.f));
        pSecond->SetStateName("Second");

        auto&& pBlend = new SR_ANIMATIONS_NS::AnimationBlendNode();
        pBlend->SetAlpha(0.5f);

        const uint32_t machine = AddMachineNode(*pGraph, pMachine);
        const uint32_t blend = pGraph->AddNode(pBlend);
        pGraph->Link(machine, blend, 0);
        pGraph->Link(machine, blend, 1);
        pGraph->Link(blend, pGraph->FindOutputNode(), 0);

        AnimationTestMachine test;
        SR_ANIMATIONS_NS::AnimationGraphInstance instance(pGraph);

        if (!RunPoseGraph(instance, *pGraph, test, 1) || !test.IsValue(2.f)) {
            SR_ERROR("AnimationTest::TestSharedPoseNode() : wrong pose of the shared node!");
            return false;
        }

        if (!instance.CrossFade("Second", 1.f, true)) {
            SR_ERROR("AnimationTest::TestSharedPoseNode() : crossfade failed!");
            return false;
        }

        if (!RunPoseGraph(instance, *pGraph, test, 2)) {
            SR_ERROR("AnimationTest::TestSharedPoseNode() : failed to run the graph!");
            return false;
        }

        auto&& pRuntime = instance.FindStateMachineRuntime(pMachine.Get());
        if (!pRuntime || !SR_EQUALS(pRuntime->transitionTime, 2.f * test.context.dt) || !test.IsValue(3.f)) {
            SR_ERROR("AnimationTest::TestSharedPoseNode() : node with two consumers must be updated once per frame!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestPoseGraphSerialization() const {
        SR_ANIMATIONS_NS::AnimationStateMachine::Ptr pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();
        pMachine->AddState(SRNew<SR_ANIMATIONS_NS::AnimationNoneState>())->SetStateName("First");

        SR_ANIMATIONS_NS::AnimationGraph::Ptr pGraph = new SR_ANIMATIONS_NS::AnimationGraph();
        pGraph->Link(AddMachineNode(*pGraph, pMachine), pGraph->FindOutputNode(), 0);

        static constexpr auto GRAPH_ID = SR_UTILS_NS::SerializationId::Create("graph");

        SR_UTILS_NS::SRASerializer serializer;
        SR_UTILS_NS::Serialization::Save(serializer, *pGraph, GRAPH_ID);

        SR_UTILS_NS::SRADeserializer deserializer;
        if (!deserializer.LoadFromString(serializer.ToString())) {
            SR_ERROR("AnimationTest::TestPoseGraphSerialization() : failed to parse saved graph!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationGraph::Ptr pLoaded = new SR_ANIMATIONS_NS::AnimationGraph();
        SR_UTILS_NS::Serialization::Load(deserializer, *pLoaded, GRAPH_ID);

        auto&& pProgram = pLoaded->GetProgram();
        if (!pProgram || pProgram->GetNodes().size() != 2) {
            SR_ERROR("AnimationTest::TestPoseGraphSerialization() : pose graph is lost!");
            return false;
        }

        auto&& pMachineNode = dynamic_cast<const SR_ANIMATIONS_NS::AnimationStateMachineNode*>(pProgram->GetNodes().front().pNode);
        if (!pMachineNode || !pMachineNode->GetMachine() || !pMachineNode->GetMachine()->HasState("First")) {
            SR_ERROR("AnimationTest::TestPoseGraphSerialization() : state machine of the node is lost!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestClipAssetFormat() const {
        const SR_UTILS_NS::Path path = CoreResLoader::GetCachePath().Concat("AnimationTestClip.animation");

        const SR_UTILS_NS::StringView clipFile =
            "sra format\n"
            "use tabs: true\n"
            "0-r:Root\n"
            "\t1-o:asset\n"
            "\t\t2-v:type\n"
            "\t\t\t3-s:AnimationClip\n"
            "\t\t2-o:ptr\n"
            "\t\t\t3-o:data\n"
            "\t\t\t\t4-v:type\n"
            "\t\t\t\t\t5-s:AnimationClipData\n"
            "\t\t\t\t4-o:ptr\n"
            "\t\t\t\t\t5-v:clipName\n"
            "\t\t\t\t\t\t6-s:Test Take\n"
            "\t\t\t\t\t5-v:speed\n"
            "\t\t\t\t\t\t6-f:2\n";

        if (!SR_UTILS_NS::FileSystem::WriteToFile(path.View(), clipFile)) {
            SR_ERROR("AnimationTest::TestClipAssetFormat() : failed to write test file!");
            return false;
        }

        auto&& pAsset = SR_UTILS_NS::Asset::Load<SR_ANIMATIONS_NS::AnimationClip>(path);
        auto&& pClip = pAsset ? pAsset->GetClip() : nullptr;
        if (!pClip) {
            SR_ERROR("AnimationTest::TestClipAssetFormat() : failed to load clip data!");
            return false;
        }

        if (pClip->GetClipName() != "Test Take" || !SR_EQUALS(pClip->GetSpeed(), 2.f)) {
            SR_ERROR("AnimationTest::TestClipAssetFormat() : clip settings are lost!");
            return false;
        }

        const SR_UTILS_NS::Path clipPath = path.RemoveSubPath(SR_UTILS_NS::ResourceManager::Instance().GetResPath());

        SR_UTILS_NS::String stateData =
            "sra format\n"
            "use tabs: true\n"
            "0-r:Root\n"
            "\t1-o:state\n"
            "\t\t2-o:clip\n"
            "\t\t\t3-v:mode\n"
            "\t\t\t\t4-s:File\n"
            "\t\t\t3-v:path\n"
            "\t\t\t\t4-s:";
        stateData += clipPath.View();
        stateData += "\n";

        SR_UTILS_NS::SRADeserializer deserializer;
        if (!deserializer.LoadFromString(stateData)) {
            SR_ERROR("AnimationTest::TestClipAssetFormat() : failed to parse state!");
            return false;
        }

        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationClipState> pState = SRNew<SR_ANIMATIONS_NS::AnimationClipState>();
        SR_UTILS_NS::Serialization::Load(deserializer, *pState, SR_UTILS_NS::SerializationId::Create("state"));

        auto&& slot = pState->GetClipSlot();
        if (slot.GetMode() != SR_UTILS_NS::AssetSlotMode::File || slot.GetData<SR_ANIMATIONS_NS::AnimationClipData>() != pClip) {
            SR_ERROR("AnimationTest::TestClipAssetFormat() : clip slot of the state is not loaded!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestGraphAssetFormat() const {
        const SR_UTILS_NS::Path path = CoreResLoader::GetCachePath().Concat("AnimationTestGraph.animator");

        const SR_UTILS_NS::StringView graphFile =
            "sra format\n"
            "use tabs: true\n"
            "0-r:Root\n"
            "\t1-o:asset\n"
            "\t\t2-v:type\n"
            "\t\t\t3-s:AnimationGraphAsset\n"
            "\t\t2-o:ptr\n"
            "\t\t\t3-o:data\n"
            "\t\t\t\t4-v:type\n"
            "\t\t\t\t\t5-s:AnimationGraph\n"
            "\t\t\t\t4-o:ptr\n"
            "\t\t\t\t\t5-a:parameters\n"
            "\t\t\t\t\t\t6-k:i\n"
            "\t\t\t\t\t\t\t7-o:d\n"
            "\t\t\t\t\t\t\t\t8-v:name\n"
            "\t\t\t\t\t\t\t\t\t9-s:Idle\n"
            "\t\t\t\t\t\t\t\t8-v:type\n"
            "\t\t\t\t\t\t\t\t\t9-s:Bool\n"
            "\t\t\t\t\t\t\t\t8-v:defaultBool\n"
            "\t\t\t\t\t\t\t\t\t9-b:true\n"
            "\t\t\t\t\t\t6-k:i\n"
            "\t\t\t\t\t\t\t7-o:d\n"
            "\t\t\t\t\t\t\t\t8-v:name\n"
            "\t\t\t\t\t\t\t\t\t9-s:Speed\n"
            "\t\t\t\t\t\t\t\t8-v:type\n"
            "\t\t\t\t\t\t\t\t\t9-s:Float\n"
            "\t\t\t\t\t\t\t\t8-v:defaultFloat\n"
            "\t\t\t\t\t\t\t\t\t9-f:1.5\n"
            "\t\t\t\t\t5-o:graph\n"
            "\t\t\t\t\t\t6-v:type\n"
            "\t\t\t\t\t\t\t7-s:FluxGraph\n"
            "\t\t\t\t\t\t6-o:ptr\n"
            "\t\t\t\t\t\t\t7-v:nextNodeId\n"
            "\t\t\t\t\t\t\t\t8-i:2\n"
            "\t\t\t\t\t\t\t7-a:nodes\n"
            "\t\t\t\t\t\t\t\t8-k:i\n"
            "\t\t\t\t\t\t\t\t\t9-o:d\n"
            "\t\t\t\t\t\t\t\t\t\t10-v:id\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-i:0\n"
            "\t\t\t\t\t\t\t\t\t\t10-v:type\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-s:Native\n"
            "\t\t\t\t\t\t\t\t\t\t10-o:native\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-v:type\n"
            "\t\t\t\t\t\t\t\t\t\t\t\t12-s:AnimationOutputNode\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-o:ptr\n"
            "\t\t\t\t\t\t\t\t8-k:i\n"
            "\t\t\t\t\t\t\t\t\t9-o:d\n"
            "\t\t\t\t\t\t\t\t\t\t10-v:id\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-i:1\n"
            "\t\t\t\t\t\t\t\t\t\t10-v:type\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-s:Native\n"
            "\t\t\t\t\t\t\t\t\t\t10-o:native\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-v:type\n"
            "\t\t\t\t\t\t\t\t\t\t\t\t12-s:AnimationBlendNode\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-o:ptr\n"
            "\t\t\t\t\t\t\t\t\t\t\t\t12-v:alpha\n"
            "\t\t\t\t\t\t\t\t\t\t\t\t\t13-f:0.75\n"
            "\t\t\t\t\t\t\t7-a:links\n"
            "\t\t\t\t\t\t\t\t8-k:i\n"
            "\t\t\t\t\t\t\t\t\t9-o:d\n"
            "\t\t\t\t\t\t\t\t\t\t10-v:sourceNode\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-i:1\n"
            "\t\t\t\t\t\t\t\t\t\t10-v:targetNode\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-i:0\n"
            "\t\t\t\t\t\t\t\t\t\t10-v:sourcePin\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-i:0\n"
            "\t\t\t\t\t\t\t\t\t\t10-v:targetPin\n"
            "\t\t\t\t\t\t\t\t\t\t\t11-i:0\n"
            "\t\t\t\t\t\t\t7-v:domain\n"
            "\t\t\t\t\t\t\t\t8-s:Animation\n";

        if (!SR_UTILS_NS::FileSystem::WriteToFile(path.View(), graphFile)) {
            SR_ERROR("AnimationTest::TestGraphAssetFormat() : failed to write test file!");
            return false;
        }

        auto&& pAsset = SR_UTILS_NS::Asset::Load<SR_ANIMATIONS_NS::AnimationGraphAsset>(path);
        auto&& pGraph = pAsset ? pAsset->GetGraph() : nullptr;
        if (!pGraph) {
            SR_ERROR("AnimationTest::TestGraphAssetFormat() : failed to load graph!");
            return false;
        }

        SR_ANIMATIONS_NS::AnimationParameterValues parameters;
        parameters.Build(pGraph->GetParameters());

        if (parameters.GetCount() != 2 || !parameters.GetBool("Idle").value_or(false) || !SR_EQUALS(parameters.GetFloat("Speed").value_or(0.f), 1.5f)) {
            SR_ERROR("AnimationTest::TestGraphAssetFormat() : parameters are not loaded!");
            return false;
        }

        auto&& pProgram = pGraph->GetProgram();
        auto&& pBlend = pProgram && pProgram->GetNodes().size() == 2 ? dynamic_cast<const SR_ANIMATIONS_NS::AnimationBlendNode*>(pProgram->GetNodes().front().pNode) : nullptr;
        if (!pBlend || !SR_EQUALS(pBlend->GetAlpha(), 0.75f)) {
            SR_ERROR("AnimationTest::TestGraphAssetFormat() : pose graph is not loaded!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestChannelSampling() const {
        SR_ANIMATIONS_NS::KeysPool pool(3);

        auto&& keys = pool.AllocateUnionKeys(3);
        keys[0].time = 0.f;
        keys[0].data.translation = SR_MATH_NS::FVector3(0.f, 0.f, 0.f);
        keys[1].time = 1.f;
        keys[1].data.translation = SR_MATH_NS::FVector3(2.f, 0.f, 0.f);
        keys[2].time = 2.f;
        keys[2].data.translation = SR_MATH_NS::FVector3(2.f, 0.f, 0.f);

        SR_ANIMATIONS_NS::AnimationChannel channel;
        channel.SetKeys(keys);
        channel.SetType(SR_ANIMATIONS_NS::AnimationChannelType::Translation);

        SR_ANIMATIONS_NS::AnimationPose pose;
        pose.SetBonesCount(1);

        uint32_t hint = 0;

        channel.Sample(0.5f, hint, pose, 0);
        if (!IsPoseTranslation(pose, 1.f)) {
            SR_ERROR("AnimationTest::TestChannelSampling() : interpolation between keys failed!");
            return false;
        }

        pose.GetTranslations()[0] = SR_MATH_NS::FVector3(5.f, 0.f, 0.f);
        channel.Sample(1.5f, hint, pose, 0);
        if (hint != 1 || !IsPoseTranslation(pose, 2.f)) {
            SR_ERROR("AnimationTest::TestChannelSampling() : interval with equal keys must overwrite the pose!");
            return false;
        }

        channel.Sample(0.25f, hint, pose, 0);
        if (hint != 0 || !IsPoseTranslation(pose, 0.5f)) {
            SR_ERROR("AnimationTest::TestChannelSampling() : sampling backwards in time failed!");
            return false;
        }

        channel.Sample(5.f, hint, pose, 0);
        if (hint != 2 || !IsPoseTranslation(pose, 2.f)) {
            SR_ERROR("AnimationTest::TestChannelSampling() : time after the last key must give the last key!");
            return false;
        }

        channel.Sample(-1.f, hint, pose, 0);
        if (hint != 0 || !IsPoseTranslation(pose, 0.f)) {
            SR_ERROR("AnimationTest::TestChannelSampling() : time before the first key must give the first key!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestConditions() const {
        SR_ANIMATIONS_NS::AnimationParameterValues parameters;
        parameters.Build({
            MakeParameter("A", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("B", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("C", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("D", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("Speed", SR_ANIMATIONS_NS::AnimationParameterType::Float),
            MakeParameter("Count", SR_ANIMATIONS_NS::AnimationParameterType::Int),
        });
        auto&& pParameters = &parameters;

        SR_ANIMATIONS_NS::StateConditionContext context;
        context.pParameters = pParameters;

        auto&& pBool = CreateBoolCondition("A", true);

        if (pBool->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : default false value must not satisfy a bool condition!");
            return false;
        }

        pParameters->SetBool("A", true);
        if (!pBool->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : bool condition is not satisfied!");
            return false;
        }

        pParameters->SetBool("A", false);
        if (pBool->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : bool condition must follow the variable!");
            return false;
        }

        auto&& pNotCondition = SRNew<SR_ANIMATIONS_NS::AnimationStateConditionNot>();
        pNotCondition->SetCondition(CreateBoolCondition("A", true));
        const SR_ANIMATIONS_NS::AnimationStateCondition::Ptr pNot(pNotCondition);

        if (!pNot->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : not condition must be satisfied by false variable!");
            return false;
        }

        pParameters->SetBool("A", true);
        if (pNot->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : not condition must fail on true variable!");
            return false;
        }

        auto&& pOrCondition = SRNew<SR_ANIMATIONS_NS::AnimationStateConditionOr>();
        pOrCondition->AddCondition(CreateBoolCondition("B", true));
        pOrCondition->AddCondition(CreateBoolCondition("C", true));
        const SR_ANIMATIONS_NS::AnimationStateCondition::Ptr pOr(pOrCondition);

        pParameters->SetBool("B", false);
        pParameters->SetBool("C", true);
        if (!pOr->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : or condition must be satisfied by any child!");
            return false;
        }

        pParameters->SetBool("C", false);
        if (pOr->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : or condition must fail when all children fail!");
            return false;
        }

        auto&& pAndCondition = SRNew<SR_ANIMATIONS_NS::AnimationStateConditionAnd>();
        pAndCondition->AddCondition(pOr);
        pAndCondition->AddCondition(CreateBoolCondition("D", true));
        const SR_ANIMATIONS_NS::AnimationStateCondition::Ptr pAnd(pAndCondition);

        pParameters->SetBool("B", true);
        pParameters->SetBool("D", true);
        if (!pAnd->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : and condition is not satisfied!");
            return false;
        }

        pParameters->SetBool("D", false);
        if (pAnd->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : and condition must fail when any child fails!");
            return false;
        }

        auto&& pFloatCondition = SRNew<SR_ANIMATIONS_NS::AnimationStateConditionFloat>();
        pFloatCondition->SetVariable("Speed", 0.5f, SR_ANIMATIONS_NS::CompareType::Greater);
        const SR_ANIMATIONS_NS::AnimationStateCondition::Ptr pFloat(pFloatCondition);

        pParameters->SetFloat("Speed", 1.f);
        if (!pFloat->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : float condition is not satisfied!");
            return false;
        }

        pParameters->SetFloat("Speed", 0.f);
        if (pFloat->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : float condition must follow the variable!");
            return false;
        }

        auto&& pIntCondition = SRNew<SR_ANIMATIONS_NS::AnimationStateConditionInt>();
        pIntCondition->SetVariable("Count", 2, SR_ANIMATIONS_NS::CompareType::GreaterOrEqual);
        const SR_ANIMATIONS_NS::AnimationStateCondition::Ptr pInt(pIntCondition);

        pParameters->SetInt("Count", 2);
        if (!pInt->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : int condition is not satisfied!");
            return false;
        }

        pParameters->SetInt("Count", 1);
        if (pInt->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : int condition must follow the variable!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestParameters() const {
        SR_ANIMATIONS_NS::AnimationParameterValues parameters;

        auto&& floatParameter = MakeParameter("Speed", SR_ANIMATIONS_NS::AnimationParameterType::Float);
        floatParameter.defaultFloat = 1.5f;

        parameters.Build({ MakeParameter("Walk", SR_ANIMATIONS_NS::AnimationParameterType::Bool), floatParameter });
        if (!SR_EQUALS(parameters.GetFloat("Speed").value_or(0.f), 1.5f)) {
            SR_ERROR("AnimationTest::TestParameters() : default value is not applied!");
            return false;
        }

        parameters.SetBool("Walk", true);
        parameters.SetFloat("Speed", 3.f);

        parameters.Build({
            MakeParameter("Jump", SR_ANIMATIONS_NS::AnimationParameterType::Trigger),
            floatParameter,
            MakeParameter("Walk", SR_ANIMATIONS_NS::AnimationParameterType::Int),
        });

        if (!SR_EQUALS(parameters.GetFloat("Speed").value_or(0.f), 3.f) || parameters.GetInt("Walk").value_or(-1) != 0) {
            SR_ERROR("AnimationTest::TestParameters() : values are not preserved by name and type on rebuild!");
            return false;
        }

        if (parameters.Find("Speed") != 1 || parameters.Find("Missing") != SR_ANIMATIONS_NS::AnimationParameterValues::InvalidId) {
            SR_ERROR("AnimationTest::TestParameters() : wrong parameter ids!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestTrigger() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSource = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pDestination = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));

        pMachine->AddTransition(pMachine->GetEntryPoint(), pSource);

        AddTransition(*pMachine, pSource, pDestination, CreateTriggerCondition("Jump"), 0.f);
        AddTransition(*pMachine, pDestination, pSource, CreateBoolCondition("Back", true), 0.f);

        AnimationTestMachine test;
        test.parameters.Build({
            MakeParameter("Jump", SR_ANIMATIONS_NS::AnimationParameterType::Trigger),
            MakeParameter("Back", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
        });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetTrigger("Jump");
        test.Run(*pMachine, *pRuntime, 2);

        if (!test.IsValue(10.f)) {
            SR_ERROR("AnimationTest::TestTrigger() : trigger did not start the transition!");
            return false;
        }

        if (test.parameters.GetBool("Jump").value_or(true)) {
            SR_ERROR("AnimationTest::TestTrigger() : trigger is not consumed by the transition!");
            return false;
        }

        test.parameters.SetBool("Back", true);
        test.Run(*pMachine, *pRuntime, 2);
        test.parameters.SetBool("Back", false);
        test.Run(*pMachine, *pRuntime, 2);

        if (!test.IsValue(0.f)) {
            SR_ERROR("AnimationTest::TestTrigger() : consumed trigger must not start the transition again!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestCrossFade() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSource = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pDestination = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));

        pSource->SetStateName("Source");
        pDestination->SetStateName("Destination");

        pMachine->AddTransition(pMachine->GetEntryPoint(), pSource);
        AddTransition(*pMachine, pSource, pDestination, CreateBoolCondition("Go", true), 0.5f);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        if (!test.IsValue(0.f)) {
            SR_ERROR("AnimationTest::TestCrossFade() : source state is not played after the entry point!");
            return false;
        }

        test.parameters.SetBool("Go", true);

        const std::array<float_t, 4> expected = { 2.5f, 5.f, 7.5f, 10.f };
        for (const float_t value : expected) {
            test.Run(*pMachine, *pRuntime, 1);
            if (!test.IsValue(value)) {
                SR_ERROR("AnimationTest::TestCrossFade() : wrong blended value! Expected: {}", value);
                return false;
            }
        }

        if (test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Enter, "Source") != 1 ||
            test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Enter, "Destination") != 1 ||
            test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Exit, "Source") != 1
        ) {
            SR_ERROR("AnimationTest::TestCrossFade() : wrong state enter/exit events!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestFixedDurationAndOffset() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSource = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pDestination = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));

        pMachine->AddTransition(pMachine->GetEntryPoint(), pSource);
        auto&& pTransition = AddTransition(*pMachine, pSource, pDestination, CreateBoolCondition("Go", true), 0.25f);
        pTransition->GetExitTime().SetFixedDuration(true);
        pTransition->SetOffset(0.5f);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Go", true);
        test.Run(*pMachine, *pRuntime, 1);

        if (!test.IsValue(5.f)) {
            SR_ERROR("AnimationTest::TestFixedDurationAndOffset() : fixed duration is not applied!");
            return false;
        }

        const uint32_t destinationIndex = pDestination->GetStateIndex();
        if (!SR_EQUALS(pRuntime->states[destinationIndex]->GetTime(), 0.625f)) {
            SR_ERROR("AnimationTest::TestFixedDurationAndOffset() : destination did not start from the offset!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 1);
        if (!test.IsValue(10.f) || pRuntime->HasTransition()) {
            SR_ERROR("AnimationTest::TestFixedDurationAndOffset() : transition did not finish in fixed time!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestExitTime() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSource = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pDestination = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));

        pMachine->AddTransition(pMachine->GetEntryPoint(), pSource);
        pMachine->AddTransition(pSource, pDestination);

        auto&& pTransition = pSource->GetTransitions().back();
        pTransition->GetExitTime().SetHasExitTime(true);
        pTransition->GetExitTime().SetExitTime(0.5f);
        pTransition->GetExitTime().SetDuration(0.f);

        AnimationTestMachine test;
        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 3);
        if (!test.IsValue(0.f)) {
            SR_ERROR("AnimationTest::TestExitTime() : transition started before the exit time!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 6);
        if (!test.IsValue(10.f)) {
            SR_ERROR("AnimationTest::TestExitTime() : transition did not happen after the exit time!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestAnyState() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pIdle = pMachine->AddState(SRNew<AnimationTestConstantState>(1.f, 1.f));
        auto&& pHit = pMachine->AddState(SRNew<AnimationTestConstantState>(2.f, 1.f));
        pIdle->SetStateName("Idle");
        pHit->SetStateName("Hit");

        pMachine->AddTransition(pMachine->GetEntryPoint(), pIdle);
        auto&& pTransition = AddTransition(*pMachine, pMachine->GetAnyState(), pHit, CreateTriggerCondition("Hit"), 0.f);
        pTransition->SetCanTransitionToSelf(false);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Hit", SR_ANIMATIONS_NS::AnimationParameterType::Trigger) });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetTrigger("Hit");
        test.Run(*pMachine, *pRuntime, 1);

        if (!test.IsValue(2.f)) {
            SR_ERROR("AnimationTest::TestAnyState() : any state transition did not happen!");
            return false;
        }

        test.parameters.SetTrigger("Hit");
        test.Run(*pMachine, *pRuntime, 1);

        if (test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Enter, "Hit") != 1 || !test.parameters.GetBool("Hit").value_or(false)) {
            SR_ERROR("AnimationTest::TestAnyState() : transition to self must be blocked and keep the trigger!");
            return false;
        }

        pTransition->SetCanTransitionToSelf(true);
        test.Run(*pMachine, *pRuntime, 1);

        if (test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Enter, "Hit") != 2 || test.parameters.GetBool("Hit").value_or(true)) {
            SR_ERROR("AnimationTest::TestAnyState() : transition to self did not restart the state!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestAnyStateInterruption() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pIdle = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pWalk = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));
        auto&& pJump = pMachine->AddState(SRNew<AnimationTestConstantState>(20.f, 1.f));

        pMachine->AddTransition(pMachine->GetEntryPoint(), pIdle);
        AddTransition(*pMachine, pIdle, pWalk, CreateBoolCondition("Walk", true), 1.f);
        AddTransition(*pMachine, pMachine->GetAnyState(), pJump, CreateTriggerCondition("Jump"), 0.f);

        AnimationTestMachine test;
        test.parameters.Build({
            MakeParameter("Walk", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("Jump", SR_ANIMATIONS_NS::AnimationParameterType::Trigger),
        });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Walk", true);
        test.Run(*pMachine, *pRuntime, 2);

        if (!pMachine->IsInTransition(*pRuntime)) {
            SR_ERROR("AnimationTest::TestAnyStateInterruption() : transition to walk is not running!");
            return false;
        }

        test.parameters.SetTrigger("Jump");
        test.Run(*pMachine, *pRuntime, 1);

        if (!test.IsValue(20.f) || pRuntime->currentState != pJump->GetStateIndex()) {
            SR_ERROR("AnimationTest::TestAnyStateInterruption() : any state transition must interrupt a running transition!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestInterruption() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSource = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pFirst = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));
        auto&& pSecond = pMachine->AddState(SRNew<AnimationTestConstantState>(20.f, 1.f));
        pFirst->SetStateName("First");

        pMachine->AddTransition(pMachine->GetEntryPoint(), pSource);
        /// выше в списке - выше приоритет: при orderedInterruption прервать переход в First может только он
        AddTransition(*pMachine, pSource, pSecond, CreateBoolCondition("Alt", true), 0.5f);
        auto&& pTransition = AddTransition(*pMachine, pSource, pFirst, CreateBoolCondition("Go", true), 0.5f);
        pTransition->SetInterruptionSource(SR_ANIMATIONS_NS::AnimationInterruptionSource::Current);

        AnimationTestMachine test;
        test.parameters.Build({
            MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
            MakeParameter("Alt", SR_ANIMATIONS_NS::AnimationParameterType::Bool),
        });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Go", true);
        test.Run(*pMachine, *pRuntime, 2);

        if (!test.IsValue(5.f)) {
            SR_ERROR("AnimationTest::TestInterruption() : wrong value before the interruption!");
            return false;
        }

        test.parameters.SetBool("Alt", true);
        test.Run(*pMachine, *pRuntime, 1);

        if (!test.IsValue(8.75f) || test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Exit, "First") != 1) {
            SR_ERROR("AnimationTest::TestInterruption() : interrupted transition must blend from the frozen pose!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 3);
        if (!test.IsValue(20.f) || pMachine->IsInTransition(*pRuntime)) {
            SR_ERROR("AnimationTest::TestInterruption() : interrupting transition did not finish!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSubStateMachine() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSubState = pMachine->AddState(SRNew<SR_ANIMATIONS_NS::AnimationSubStateMachineState>());
        auto&& pAfter = pMachine->AddState(SRNew<AnimationTestConstantState>(2.f, 1.f));
        pMachine->AddTransition(pMachine->GetEntryPoint(), pSubState);
        AddTransition(*pMachine, pSubState, pAfter, SR_ANIMATIONS_NS::AnimationStateCondition::Ptr(), 0.f);

        auto&& pSubMachine = pSubState->GetSubMachineMutable();
        auto&& pInner = pSubMachine->AddState(SRNew<AnimationTestConstantState>(1.f, 1.f));
        pInner->SetStateName("Inner");
        pSubMachine->AddTransition(pSubMachine->GetEntryPoint(), pInner);
        AddTransition(*pSubMachine, pInner, pSubMachine->GetExitState(), CreateBoolCondition("Done", true), 0.f);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Done", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 2);

        auto&& pCurrent = pMachine->GetCurrentState(*pRuntime);
        if (!test.IsValue(1.f) || !pCurrent || pCurrent->GetStateName() != "Inner" || !pMachine->IsStateActive("Inner", *pRuntime)) {
            SR_ERROR("AnimationTest::TestSubStateMachine() : nested state machine is not played!");
            return false;
        }

        test.parameters.SetBool("Done", true);
        test.Run(*pMachine, *pRuntime, 2);

        if (!test.IsValue(2.f)) {
            SR_ERROR("AnimationTest::TestSubStateMachine() : transition from the nested machine did not happen after its exit!");
            return false;
        }

        test.parameters.SetBool("Done", false);

        if (!pMachine->Play("Inner", 0.f, *pRuntime, &test.events)) {
            SR_ERROR("AnimationTest::TestSubStateMachine() : failed to play a nested state!");
            return false;
        }

        test.Run(*pMachine, *pRuntime, 2);
        if (!test.IsValue(1.f)) {
            SR_ERROR("AnimationTest::TestSubStateMachine() : nested state is not played after Play!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestRootExit() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pState = pMachine->AddState(SRNew<AnimationTestConstantState>(1.f, 1.f));
        pState->SetStateName("State");

        pMachine->AddTransition(pMachine->GetEntryPoint(), pState);
        AddTransition(*pMachine, pState, pMachine->GetExitState(), CreateBoolCondition("Restart", true), 0.f);

        AnimationTestMachine test;
        test.parameters.Build({ MakeParameter("Restart", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pRuntime = pMachine->CreateRuntime();

        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Restart", true);
        test.Run(*pMachine, *pRuntime, 1);
        test.parameters.SetBool("Restart", false);
        test.Run(*pMachine, *pRuntime, 1);

        if (!test.IsValue(1.f) ||
            test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Enter, "State") != 2 ||
            test.CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType::Exit, "State") != 1
        ) {
            SR_ERROR("AnimationTest::TestRootExit() : root machine must restart from the entry after exit!");
            return false;
        }

        return true;
    }

    bool AnimationTest::TestSharedDefinition() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSource = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pDestination = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));

        pMachine->AddTransition(pMachine->GetEntryPoint(), pSource);
        pMachine->AddTransition(pSource, pDestination);

        auto&& pTransition = pSource->GetTransitions().back();
        pTransition->SetCondition(CreateBoolCondition("Go", true));
        pTransition->GetExitTime().SetHasExitTime(false);
        pTransition->GetExitTime().SetDuration(0.f);

        AnimationTestMachine first;
        first.parameters.Build({ MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        AnimationTestMachine second;
        second.parameters.Build({ MakeParameter("Go", SR_ANIMATIONS_NS::AnimationParameterType::Bool) });

        auto&& pFirstRuntime = pMachine->CreateRuntime();
        auto&& pSecondRuntime = pMachine->CreateRuntime();

        first.parameters.SetBool("Go", true);

        first.Run(*pMachine, *pFirstRuntime, 2);
        second.Run(*pMachine, *pSecondRuntime, 2);

        if (!first.IsValue(10.f) || !second.IsValue(0.f)) {
            SR_ERROR("AnimationTest::TestSharedDefinition() : runtimes of one state machine must not affect each other!");
            return false;
        }

        if (pFirstRuntime->currentState != pDestination->GetStateIndex() || pSecondRuntime->currentState != pSource->GetStateIndex()) {
            SR_ERROR("AnimationTest::TestSharedDefinition() : wrong active state!");
            return false;
        }

        return true;
    }

    SR_ANIMATIONS_NS::AnimationParameter AnimationTest::MakeParameter(SR_UTILS_NS::StringAtom name, SR_ANIMATIONS_NS::AnimationParameterType type) {
        SR_ANIMATIONS_NS::AnimationParameter parameter;
        parameter.name = name;
        parameter.type = type;
        return parameter;
    }

    SR_ANIMATIONS_NS::AnimationStateCondition::Ptr AnimationTest::CreateBoolCondition(SR_UTILS_NS::StringAtom name, bool value) {
        auto&& pCondition = SRNew<SR_ANIMATIONS_NS::AnimationStateConditionBool>();
        pCondition->SetVariable(name, value);
        return SR_ANIMATIONS_NS::AnimationStateCondition::Ptr(pCondition);
    }

    bool AnimationTest::IsPoseTranslation(const SR_ANIMATIONS_NS::AnimationPose& pose, float_t x) {
        return pose.GetBonesCount() > 0 && SR_EQUALS(pose.GetTranslations()[0].x, x);
    }

    SR_ANIMATIONS_NS::AnimationStateCondition::Ptr AnimationTest::CreateTriggerCondition(SR_UTILS_NS::StringAtom name) {
        auto&& pCondition = SRNew<SR_ANIMATIONS_NS::AnimationStateConditionTrigger>();
        pCondition->SetVariable(name);
        return SR_ANIMATIONS_NS::AnimationStateCondition::Ptr(pCondition);
    }

    SR_ANIMATIONS_NS::AnimationStateTransition* AnimationTest::AddTransition(SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationState* pFrom, SR_ANIMATIONS_NS::AnimationState* pTo, const SR_ANIMATIONS_NS::AnimationStateCondition::Ptr& pCondition, float_t duration) {
        machine.AddTransition(pFrom, pTo);

        auto&& pTransition = pFrom->GetTransitions().back();
        pTransition->SetCondition(pCondition);
        pTransition->GetExitTime().SetHasExitTime(false);
        pTransition->GetExitTime().SetDuration(duration);

        return pTransition.Get();
    }

    AnimationTestStateRuntime& AnimationTest::GetTestStateRuntime(SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime, const SR_ANIMATIONS_NS::AnimationState* pState) {
        return static_cast<AnimationTestStateRuntime&>(*runtime.states[pState->GetStateIndex()]);
    }

    SR_ANIMATIONS_NS::AnimationStateMachineRuntime& AnimationTest::GetSubMachineRuntime(SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime, const SR_ANIMATIONS_NS::AnimationState* pSubState) {
        auto&& subRuntime = static_cast<SR_ANIMATIONS_NS::AnimationSubStateMachineRuntime&>(*runtime.states[pSubState->GetStateIndex()]);
        return *subRuntime.machine;
    }

    /// ----------------------------------------------------------------------------------------------------------------

    AnimationTestMachine::AnimationTestMachine() {
        referencePose.SetBonesCount(1);

        context.dt = 0.125f;
        context.pPose = &pose;
        context.pPosePool = &posePool;
        context.pReferencePose = &referencePose;
        context.pParameters = &parameters;
        context.pStateEvents = &events;
    }

    void AnimationTestMachine::Run(const SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime, uint32_t frames) {
        for (uint32_t i = 0; i < frames; ++i) {
            SR_MAYBE_UNUSED const bool hasPose = RunFrame(machine, runtime);
        }
    }

    bool AnimationTestMachine::RunFrame(const SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime) {
        ++context.frame;
        pose.CopyFrom(referencePose);
        context.pPose = nullptr;
        machine.Update(context, runtime);
        context.pPose = &pose;
        return machine.Evaluate(context, runtime);
    }

    bool AnimationTestMachine::IsValue(float_t value) const {
        return pose.GetBonesCount() > 0 && SR_EQUALS(pose.GetTranslations()[0].x, value);
    }

    uint32_t AnimationTestMachine::CountEvents(SR_ANIMATIONS_NS::AnimationStateEventType type, SR_UTILS_NS::StringAtom stateName) const {
        uint32_t count = 0;
        for (auto&& event : events) {
            if (event.type == type && event.stateName == stateName) {
                ++count;
            }
        }
        return count;
    }

    uint32_t AnimationTestMachine::FindEvent(SR_ANIMATIONS_NS::AnimationStateEventType type, SR_UTILS_NS::StringAtom stateName) const {
        for (uint32_t i = 0; i < events.size(); ++i) {
            if (events[i].type == type && events[i].stateName == stateName) {
                return i;
            }
        }
        return SR_ID_INVALID;
    }
}

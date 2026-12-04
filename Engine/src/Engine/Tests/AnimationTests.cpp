//
// Created by Monika on 04.12.2026.
//

#include <Engine/Tests/AnimationTests.h>

#include <Graphics/Animations/AnimationChannel.h>
#include <Graphics/Animations/AnimationPose.h>
#include <Graphics/Animations/AnimationClip.h>

#include <Utils/FileSystem/FileSystem.h>
#include <Utils/Serialization/SRASerialization.h>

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

        context.pPose->GetTranslations()[0] = SR_MATH_NS::FVector3(m_value, 0.f, 0.f);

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

    SR_UTILS_NS::TestExecutionResult AnimationTest::Run() {
        SR_TRACY_ZONE;

        if (!TestChannelSampling()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestConditions()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestCrossFade()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestExitTime()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestSharedDefinition()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        if (!TestClipAssetFormat()) {
            return SR_UTILS_NS::TestExecutionResult::Error;
        }

        return SR_UTILS_NS::TestExecutionResult::Success;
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
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::IAnimationDataSet> pParameters = SRNew<SR_ANIMATIONS_NS::IAnimationDataSet>();

        SR_ANIMATIONS_NS::StateConditionContext context;
        context.pParameters = pParameters.Get();

        auto&& pBool = CreateBoolCondition("A", true);

        if (pBool->IsSuitable(context)) {
            SR_ERROR("AnimationTest::TestConditions() : unset variable must not satisfy a bool condition!");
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

        return true;
    }

    bool AnimationTest::TestCrossFade() const {
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::AnimationStateMachine> pMachine = SRNew<SR_ANIMATIONS_NS::AnimationStateMachine>();

        auto&& pSource = pMachine->AddState(SRNew<AnimationTestConstantState>(0.f, 1.f));
        auto&& pDestination = pMachine->AddState(SRNew<AnimationTestConstantState>(10.f, 1.f));

        pMachine->AddTransition(pMachine->GetEntryPoint(), pSource);
        pMachine->AddTransition(pSource, pDestination);

        auto&& pTransition = pSource->GetTransitions().back();
        pTransition->SetCondition(CreateBoolCondition("Go", true));
        pTransition->GetExitTime().SetHasExitTime(false);
        pTransition->GetExitTime().SetDuration(0.5f);

        auto&& pRuntime = pMachine->CreateRuntime(nullptr);

        SR_ANIMATIONS_NS::AnimationPose referencePose;
        referencePose.SetBonesCount(1);

        SR_ANIMATIONS_NS::AnimationPose pose;
        SR_ANIMATIONS_NS::AnimationPosePool posePool;

        SR_ANIMATIONS_NS::UpdateContext context;
        context.dt = 0.125f;
        context.pPose = &pose;
        context.pPosePool = &posePool;
        context.pReferencePose = &referencePose;

        RunStateMachine(*pMachine, *pRuntime, context, 1);
        if (!IsPoseTranslation(pose, 0.f)) {
            SR_ERROR("AnimationTest::TestCrossFade() : source state is not played after the entry point!");
            return false;
        }

        pRuntime->pParameters->SetBool("Go", true);

        const std::array<float_t, 4> expected = { 2.5f, 5.f, 7.5f, 10.f };
        for (const float_t value : expected) {
            RunStateMachine(*pMachine, *pRuntime, context, 1);
            if (!IsPoseTranslation(pose, value)) {
                SR_ERROR("AnimationTest::TestCrossFade() : wrong blended value! Expected: {}", value);
                return false;
            }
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

        auto&& pRuntime = pMachine->CreateRuntime(nullptr);

        SR_ANIMATIONS_NS::AnimationPose referencePose;
        referencePose.SetBonesCount(1);

        SR_ANIMATIONS_NS::AnimationPose pose;
        SR_ANIMATIONS_NS::AnimationPosePool posePool;

        SR_ANIMATIONS_NS::UpdateContext context;
        context.dt = 0.125f;
        context.pPose = &pose;
        context.pPosePool = &posePool;
        context.pReferencePose = &referencePose;

        RunStateMachine(*pMachine, *pRuntime, context, 3);
        if (!IsPoseTranslation(pose, 0.f)) {
            SR_ERROR("AnimationTest::TestExitTime() : transition started before the exit time!");
            return false;
        }

        RunStateMachine(*pMachine, *pRuntime, context, 6);
        if (!IsPoseTranslation(pose, 10.f)) {
            SR_ERROR("AnimationTest::TestExitTime() : transition did not happen after the exit time!");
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

        auto&& pFirstRuntime = pMachine->CreateRuntime(nullptr);
        auto&& pSecondRuntime = pMachine->CreateRuntime(nullptr);

        SR_ANIMATIONS_NS::AnimationPose referencePose;
        referencePose.SetBonesCount(1);

        SR_ANIMATIONS_NS::AnimationPose firstPose;
        SR_ANIMATIONS_NS::AnimationPose secondPose;
        SR_ANIMATIONS_NS::AnimationPosePool posePool;

        SR_ANIMATIONS_NS::UpdateContext context;
        context.dt = 0.125f;
        context.pPosePool = &posePool;
        context.pReferencePose = &referencePose;

        pFirstRuntime->pParameters->SetBool("Go", true);

        context.pPose = &firstPose;
        RunStateMachine(*pMachine, *pFirstRuntime, context, 2);

        context.pPose = &secondPose;
        RunStateMachine(*pMachine, *pSecondRuntime, context, 2);

        if (!IsPoseTranslation(firstPose, 10.f) || !IsPoseTranslation(secondPose, 0.f)) {
            SR_ERROR("AnimationTest::TestSharedDefinition() : runtimes of one state machine must not affect each other!");
            return false;
        }

        const uint32_t sourceIndex = pSource->GetStateIndex();
        const uint32_t destinationIndex = pDestination->GetStateIndex();

        if (pFirstRuntime->activeStates.size() != 1 || pFirstRuntime->activeStates[0] != destinationIndex ||
            pSecondRuntime->activeStates.size() != 1 || pSecondRuntime->activeStates[0] != sourceIndex
        ) {
            SR_ERROR("AnimationTest::TestSharedDefinition() : wrong active state!");
            return false;
        }

        return true;
    }

    SR_ANIMATIONS_NS::AnimationStateCondition::Ptr AnimationTest::CreateBoolCondition(SR_UTILS_NS::StringAtom name, bool value) {
        auto&& pCondition = SRNew<SR_ANIMATIONS_NS::AnimationStateConditionBool>();
        pCondition->SetVariable(name, value);
        return SR_ANIMATIONS_NS::AnimationStateCondition::Ptr(pCondition);
    }

    bool AnimationTest::IsPoseTranslation(const SR_ANIMATIONS_NS::AnimationPose& pose, float_t x) {
        return pose.GetBonesCount() > 0 && SR_EQUALS(pose.GetTranslations()[0].x, x);
    }

    void AnimationTest::RunStateMachine(const SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationStateMachineRuntime& runtime, SR_ANIMATIONS_NS::UpdateContext& context, uint32_t frames) {
        for (uint32_t i = 0; i < frames; ++i) {
            ++context.frame;
            context.pPose->CopyFrom(*context.pReferencePose);
            machine.Update(context, runtime);
        }
    }
}

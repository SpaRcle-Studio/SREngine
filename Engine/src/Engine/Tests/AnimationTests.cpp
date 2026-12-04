//
// Created by Monika on 04.12.2026.
//

#include <Engine/Tests/AnimationTests.h>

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
            ++context.frame;
            pose.CopyFrom(referencePose);
            context.pPose = nullptr;
            machine.Update(context, runtime);
            context.pPose = &pose;
            machine.Evaluate(context, runtime);
        }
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
}

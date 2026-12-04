//
// Created by Monika on 18.08.2026.
//

#include <Engine/Engine.h>
#include <Engine/GUI/FluxEditor/FluxEditor.h>
#include <Engine/GUI/EditorGUI.h>

#include <Graphics/Animations/AnimationPoseNodes.h>
#include <Graphics/Animations/AnimationValueNodes.h>
#include <Graphics/Animations/AnimationSlotNode.h>
#include <Graphics/Animations/AnimationSubGraph.h>
#include <Graphics/Animations/Animator.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>
#include <ImmediateGUI/GUI/NodeEditor.h>

#include <Utils/Common/EnumReflector.h>
#include <Utils/Common/StringUtils.h>
#include <Utils/Common/SubscriptionMessage.h>
#include <Utils/Events/Broadcaster.h>
#include <Utils/FileSystem/FileDialog.h>
#include <Utils/FileSystem/VFS.h>
#include <Utils/Flux/Graph/FluxGraphClipboard.h>
#include <Utils/Flux/Runtime/FluxComponent.h>
#include <Utils/Flux/Runtime/FluxRuntime.h>
#include <Utils/Reflection/Method.h>
#include <Utils/Reflection/Property.h>
#include <Utils/Reflection/Value.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/TypeTraits/Factory.h>
#include <Utils/World/Scene.h>
#include <Utils/TypeTraits/SRClassMeta.h>
#include <Utils/Platform/Platform.h>

#include <Codegen/FluxEditor.generated.hpp>
#include <Engine/EngineCommands.h>

namespace SR_CORE_GUI_NS {
    namespace {
        const SR_MATH_NS::FColor SR_FLUX_HINT_COLOR = SR_MATH_NS::FColor(0.7f, 0.7f, 0.7f, 1.0f);
        const SR_MATH_NS::FColor SR_FLUX_ERROR_COLOR = SR_MATH_NS::FColor(1.0f, 0.25f, 0.25f, 1.0f);

        SR_NODISCARD bool HasName(const SR_FLUX_NS::FluxGraphNodeType type) {
            return type == SR_FLUX_NS::FluxGraphNodeType::Event ||
                type == SR_FLUX_NS::FluxGraphNodeType::ReadVariable ||
                type == SR_FLUX_NS::FluxGraphNodeType::WriteVariable;
        }

        SR_NODISCARD bool HasCallable(const SR_FLUX_NS::FluxGraphNodeType type) {
            return type == SR_FLUX_NS::FluxGraphNodeType::Invoke ||
                type == SR_FLUX_NS::FluxGraphNodeType::Evaluate;
        }

        SR_NODISCARD bool IsVariableNode(const SR_FLUX_NS::FluxGraphNodeType type) {
            return type == SR_FLUX_NS::FluxGraphNodeType::ReadVariable ||
                type == SR_FLUX_NS::FluxGraphNodeType::WriteVariable;
        }
    }

    FluxEditor::FluxEditor()
        : Super("Flux")
    { }

    void FluxEditor::Init() {
        Super::Init();

        m_valueDrawers.emplace_back(new ValuePropertyDrawer());

        m_onCommandRedoSubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_ON_COMMAND_REDO_ID, [this](const SR_UTILS_NS::SubscriptionMessage& msg) {
            m_skipInspect = true;
            m_previewCompiled = false;
        });
        m_onCommandUndoSubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_ON_COMMAND_UNDO_ID, [this](const SR_UTILS_NS::SubscriptionMessage& msg) {
            m_skipInspect = true;
            m_previewCompiled = false;
        });
        m_doInspectEntitySubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_DO_INSPECT_ENTITY_ID, [this](const SR_UTILS_NS::SubscriptionMessage& msg) {
            const SR_UTILS_NS::StringAtom className = msg.GetStringAtom("ClassName");
            if (className != SR_FLUX_NS::FluxComponent::GetClassStaticName() && className != SR_ANIMATIONS_NS::Animator::GetClassStaticName()) {
                return;
            }
            const auto entityId = msg.GetInt("EntityId");
            auto&& pEngine = dynamic_cast<EditorGUI*>(GetManager())->GetEngine();
            auto&& pEntity = pEngine->GetScene()->GetEntityController()->FindById(entityId);
            if (!pEntity) {
                SR_ERROR("FluxEditor::Init() : failed to find entity with id: {}", entityId);
                return;
            }
            if (auto&& pAnimator = pEntity.DynamicCast<SR_ANIMATIONS_NS::Animator>()) {
                InspectAnimator(pAnimator);
                return;
            }
            if (auto&& pFlux = pEntity.DynamicCast<SR_FLUX_NS::FluxComponent>()) {
                if (pFlux->GetGraphSlot().GetMode() == SR_UTILS_NS::AssetSlotMode::Embedded) {
                    InspectEmbedded(pFlux->GetGraph());
                }
                else {
                    Inspect(pFlux->GetGraphPath());
                }
                m_fluxComponent = pFlux;
                AttachRuntime();
            }
        });
    }

    void FluxEditor::AttachRuntime() {
        SR_HTYPES_NS::Ref<SR_FLUX_NS::FluxRuntime> pRuntime;
        if (auto&& pComponent = m_fluxComponent.Lock()) {
            pRuntime = pComponent->GetRuntime();
        }

        if (m_runtime ? m_runtime.GetUnchecked() == pRuntime.Get() : !pRuntime) {
            return;
        }

        DetachRuntime();

        m_runtime = pRuntime;
        if (pRuntime) {
            pRuntime->SetOnInstructionExecutedCallback([this](auto&&, auto&& instruction) {
                m_executedNodes.insert(MakeExecutedNodeKey(instruction.debugGraph, instruction.debugId));
            });
        }
    }

    void FluxEditor::DetachRuntime() {
        if (auto&& pRuntime = m_runtime.Lock()) {
            pRuntime->SetOnInstructionExecutedCallback({});
        }
        m_runtime.Reset();
        m_executedNodes.clear();
    }

    uint64_t FluxEditor::MakeExecutedNodeKey(const uint32_t debugGraph, const uint32_t nodeId) {
        return (static_cast<uint64_t>(debugGraph) << 32u) | static_cast<uint64_t>(nodeId);
    }

    uint32_t FluxEditor::GetDebugGraph(const SR_FLUX_NS::FluxGraph& graph) {
        auto&& pOwner = graph.GetOwner();
        if (!pOwner) {
            return 0;
        }

        auto&& functions = pOwner->GetFunctions();
        for (uint32_t i = 0; i < functions.size(); ++i) {
            if (functions[i].GetGraph() == &graph) {
                return i + 1;
            }
        }

        return 0;
    }

    void FluxEditor::ResetInspected() {
        DetachRuntime();
        m_fluxComponent.Reset();
        m_graphAsset.Reset();
        m_pGraph.Reset();
        m_animationGraph.Reset();
        m_animator.Reset();
        m_openedFunction = SR_UTILS_NS::StringAtom();
        m_hasFunctionRequest = false;
        m_animatorPath.clear();
        m_requestedStep = SR_ID_INVALID;
        m_requestedDepth = SR_ID_INVALID;
        m_currentFile = SR_UTILS_NS::Path();
        m_previewCompiled = false;

        if (m_nodeGraphEditor) {
            m_nodeGraphEditor->ClearSelection();
            m_nodeGraphEditor->ResetEditor();
        }
    }

    void FluxEditor::Inspect(const SR_UTILS_NS::Path& path) {
        ResetInspected();

        if (path.IsEmpty()) {
            return;
        }

        m_currentFile = path;

        Open();
        Focus();

        auto&& loadPath = path.RemoveSubPath(SR_UTILS_NS::ResourceManager::Instance().GetResPath());

        if (SR_ANIMATIONS_NS::AnimationGraphAsset::GetMetaStatic()->HasExtension(path.GetExtension())) {
            auto&& pAsset = SR_UTILS_NS::Asset::Load<SR_ANIMATIONS_NS::AnimationGraphAsset>(loadPath);
            if (!pAsset || !pAsset->GetGraph()) {
                SR_ERROR("FluxEditor::Inspect() : failed to load animator asset: {}", loadPath);
                return;
            }
            InspectAnimationGraph(pAsset->GetGraph(), pAsset);
            return;
        }

        auto&& pAsset = SR_UTILS_NS::Asset::Load<SR_FLUX_NS::FluxGraphAsset>(loadPath);
        if (!pAsset || !pAsset->GetGraph()) {
            SR_ERROR("FluxEditor::Inspect() : failed to load flux graph asset: {}", loadPath);
            return;
        }

        m_graphAsset = pAsset;
        m_pGraph = pAsset->GetGraph();
    }

    void FluxEditor::InspectEmbedded(SR_FLUX_NS::FluxGraph* pGraph, const SR_UTILS_NS::DataAsset::Ptr& pOwnerAsset) {
        ResetInspected();

        m_graphAsset = pOwnerAsset;
        m_pGraph = pGraph;

        if (!m_pGraph) {
            return;
        }

        Open();
        Focus();
    }

    void FluxEditor::InspectAnimator(const SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator>& pAnimator) {
        ResetInspected();

        if (!pAnimator) {
            return;
        }

        pAnimator->SyncSources();

        SR_UTILS_NS::DataAsset::Ptr pAsset;
        auto&& slot = pAnimator->GetGraphSlot();
        if (slot.GetMode() == SR_UTILS_NS::AssetSlotMode::File) {
            pAsset = SR_UTILS_NS::DynamicPointerCast<SR_UTILS_NS::DataAsset>(slot.GetAsset());
        }

        InspectAnimationGraph(pAnimator->GetGraph(), pAsset);
        m_animator = pAnimator;
        m_currentFile = pAnimator->GetGraphPath();

        Open();
        Focus();
    }

    void FluxEditor::InspectAnimationGraph(const SR_ANIMATIONS_NS::AnimationGraph::Ptr& pGraph, const SR_UTILS_NS::DataAsset::Ptr& pAsset) {
        m_animationGraph = pGraph;
        m_graphAsset = pAsset;
        m_pGraph = pGraph ? pGraph->GetPoseGraph() : nullptr;
    }

    SR_HTYPES_NS::Ref<SR_UTILS_NS::SRClass> FluxEditor::GetCommandRoot() const {
        if (m_animationGraph) {
            return m_animationGraph.DynamicCast<SR_UTILS_NS::SRClass>();
        }
        return m_pGraph.DynamicCast<SR_UTILS_NS::SRClass>();
    }

    void FluxEditor::OpenAnimatorStep(const uint32_t step) {
        m_requestedStep = step;
    }

    uint32_t FluxEditor::MakeTransitionStep(const uint32_t stateIndex, const uint32_t transitionIndex) {
        return TransitionStepFlag | (stateIndex << 16) | (transitionIndex & 0xFFFFu);
    }

    void FluxEditor::DrawTransitionRule(SR_ANIMATIONS_NS::AnimationStateMachine& machine, SR_ANIMATIONS_NS::AnimationStateTransition& transition) {
        uint32_t stateIndex = SR_ID_INVALID;
        uint32_t transitionIndex = SR_ID_INVALID;

        auto&& states = machine.GetStates();
        for (uint32_t i = 0; i < states.size() && stateIndex == SR_ID_INVALID; ++i) {
            if (!states[i]) {
                continue;
            }

            auto&& transitions = states[i]->GetTransitions();
            for (uint32_t j = 0; j < transitions.size(); ++j) {
                if (transitions[j].Get() == &transition) {
                    stateIndex = i;
                    transitionIndex = j;
                    break;
                }
            }
        }

        if (stateIndex == SR_ID_INVALID) {
            return;
        }

        SR_IMMEDIATE_GUI_NS::Separator();
        SR_IMMEDIATE_GUI_NS::Text("Rule graph");

        if (!transition.GetRuleGraph()) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "The transition can also require a graph returning a bool.");
            if (SR_IMMEDIATE_GUI_NS::Button("Create rule graph")) {
                BeginGraphChange();
                transition.CreateRuleGraph();
                OpenAnimatorStep(MakeTransitionStep(stateIndex, transitionIndex));
            }
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::Button("Open rule graph")) {
            OpenAnimatorStep(MakeTransitionStep(stateIndex, transitionIndex));
        }

        SR_IMMEDIATE_GUI_NS::SameLine();

        if (SR_IMMEDIATE_GUI_NS::Button("Remove rule graph")) {
            BeginGraphChange();
            transition.RemoveRuleGraph();
        }
    }

    void FluxEditor::OpenAnimatorDepth(const uint32_t depth) {
        m_requestedDepth = depth;
        m_requestedStep = SR_ID_INVALID;
    }

    FluxEditor::AnimatorLocation FluxEditor::ResolveAnimatorPath(const SR_HTYPES_NS::Function<void(uint32_t, SR_UTILS_NS::StringAtom)>* pOnStep) const {
        AnimatorLocation location;
        location.pGraph = const_cast<SR_FLUX_NS::FluxGraph*>(m_pGraph.Get());

        if (!m_animationGraph) {
            return location;
        }

        for (; location.depth < m_animatorPath.size(); ++location.depth) {
            const uint32_t step = m_animatorPath[location.depth];
            SR_UTILS_NS::StringAtom title;

            if (location.pMachine && (step & TransitionStepFlag) != 0) {
                auto&& pState = location.pMachine->GetStateOrNull((step & ~TransitionStepFlag) >> 16);
                const uint32_t transitionIndex = step & 0xFFFFu;
                if (!pState || transitionIndex >= pState->GetTransitions().size()) {
                    break;
                }

                auto&& pTransition = pState->GetTransitions()[transitionIndex];
                if (!pTransition || !pTransition->GetRuleGraph()) {
                    break;
                }

                if (pOnStep) {
                    auto&& pTarget = location.pMachine->GetStateOrNull(static_cast<uint32_t>(pTransition->GetTargetIndex()));
                    title = SR_FORMAT("Rule: {} -> {}", pState->GetStateName(), pTarget ? pTarget->GetStateName() : SR_UTILS_NS::StringAtom());
                }

                location.pGraph = pTransition->GetRuleGraph();
                location.pMachine = nullptr;
            }
            else if (location.pMachine) {
                auto&& pState = location.pMachine->GetStateOrNull(step);
                if (auto&& pSubState = dynamic_cast<SR_ANIMATIONS_NS::AnimationSubStateMachineState*>(pState); pSubState && pSubState->GetSubMachine()) {
                    location.pMachine = const_cast<SR_ANIMATIONS_NS::AnimationStateMachine*>(pSubState->GetSubMachine().Get());
                    title = pSubState->GetStateName();
                }
                else if (auto&& pGraphState = dynamic_cast<SR_ANIMATIONS_NS::AnimationGraphState*>(pState); pGraphState && pGraphState->GetSubGraph()) {
                    location.pGraph = pGraphState->GetSubGraph();
                    location.pMachine = nullptr;
                    title = pGraphState->GetStateName();
                }
                else {
                    break;
                }
            }
            else if (step == EventGraphStep) {
                if (location.depth != 0 || !m_animationGraph->GetEventGraph()) {
                    break;
                }
                location.pGraph = m_animationGraph->GetEventGraph();
                title = "Event Graph";
            }
            else {
                auto&& pNode = location.pGraph ? location.pGraph->GetNode(step) : nullptr;
                auto&& pNative = pNode ? pNode->GetNative().Get() : nullptr;
                if (auto&& pMachineNode = dynamic_cast<const SR_ANIMATIONS_NS::AnimationStateMachineNode*>(pNative); pMachineNode && pMachineNode->GetMachine()) {
                    location.pMachine = const_cast<SR_ANIMATIONS_NS::AnimationStateMachine*>(pMachineNode->GetMachine().Get());
                    title = pMachineNode->GetTitle();
                }
                else if (auto&& pSubGraphNode = dynamic_cast<const SR_ANIMATIONS_NS::AnimationSubGraphNode*>(pNative); pSubGraphNode && pSubGraphNode->GetSubGraph()) {
                    location.pGraph = pSubGraphNode->GetSubGraph();
                    title = pSubGraphNode->GetTitle();
                }
                else {
                    break;
                }
            }

            if (pOnStep) {
                (*pOnStep)(location.depth + 1, title);
            }
        }

        return location;
    }

    SR_FLUX_NS::FluxGraphDomain FluxEditor::GetCanvasDomain() const {
        auto&& pGraph = m_animationGraph && m_openedFunction.empty() ? GetGraph() : m_pGraph.Get();
        return pGraph ? pGraph->GetDomain() : SR_FLUX_NS::FluxGraphDomain::Logic;
    }

    SR_ANIMATIONS_NS::AnimationStateMachine* FluxEditor::GetOpenedMachine() const {
        return ResolveAnimatorPath().pMachine;
    }

    SR_ANIMATIONS_NS::AnimationStateMachineRuntime* FluxEditor::GetOpenedMachineRuntime() const {
        auto&& pInstance = m_animator ? m_animator->GetGraphInstance() : nullptr;
        auto&& pNode = pInstance && !m_animatorPath.empty() && m_pGraph ? m_pGraph->GetNode(m_animatorPath.front()) : nullptr;
        auto&& pMachineNode = pNode ? dynamic_cast<const SR_ANIMATIONS_NS::AnimationStateMachineNode*>(pNode->GetNative().Get()) : nullptr;
        if (!pMachineNode) {
            return nullptr;
        }

        auto&& pRuntime = pInstance->FindStateMachineRuntime(pMachineNode->GetMachine().Get());
        for (uint32_t i = 1; i < m_animatorPath.size(); ++i) {
            const uint32_t stateIndex = m_animatorPath[i];
            if (!pRuntime || stateIndex >= pRuntime->states.size()) {
                return nullptr;
            }

            auto&& pSubRuntime = dynamic_cast<SR_ANIMATIONS_NS::AnimationSubStateMachineRuntime*>(pRuntime->states[stateIndex].Get());
            if (!pSubRuntime || !pSubRuntime->machine) {
                return nullptr;
            }

            pRuntime = pSubRuntime->machine.Get();
        }

        return pRuntime;
    }

    SR_FLUX_NS::FluxGraph* FluxEditor::GetGraph() const {
        auto&& pRoot = const_cast<SR_FLUX_NS::FluxGraph*>(m_pGraph.Get());
        if (pRoot && !m_openedFunction.empty()) {
            if (auto&& pFunction = pRoot->FindFunction(m_openedFunction)) {
                return pFunction->GetGraph();
            }
        }
        if (pRoot && !m_animatorPath.empty()) {
            return ResolveAnimatorPath().pGraph;
        }
        return pRoot;
    }

    void FluxEditor::BeginGraphChange() {
        if (m_serializer || !m_pGraph) {
            return;
        }

        m_serializer = SR_CORE_NS::Commands::CreateSerializer();
        if (m_animationGraph) {
            SR_UTILS_NS::Serialization::Save(*m_serializer, *m_animationGraph, SR_UTILS_NS::COMMAND_DATA_ID);
        }
        else {
            SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pGraph, SR_UTILS_NS::COMMAND_DATA_ID);
        }
        m_previewCompiled = false;
    }

    void FluxEditor::OpenFunction(const SR_UTILS_NS::StringAtom name) {
        m_requestedFunction = name;
        m_hasFunctionRequest = true;
    }

    void* FluxEditor::ToUserData(const uint32_t value) {
        /// нулевой указатель означает отсутствие данных, поэтому значения смещены на единицу
        return reinterpret_cast<void*>(static_cast<uintptr_t>(value) + 1);
    }

    uint32_t FluxEditor::FromUserData(const void* pUserData) {
        return pUserData ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pUserData) - 1) : SR_UINT32_MAX;
    }

    bool FluxEditor::IsHoveredImpl() const {
        return Super::IsHoveredImpl() || (m_nodeGraphEditor && m_nodeGraphEditor->IsHovered());
    }

    bool FluxEditor::IsFocusedImpl() const {
        return Super::IsFocusedImpl() || (m_nodeGraphEditor && m_nodeGraphEditor->IsFocused());
    }

    void FluxEditor::DrawNodeEditor() {
        SR_TRACY_ZONE;

        if (!m_nodeGraphEditor) {
            return;
        }

        ApplyCanvasRequests();
        AttachRuntime();
        DrawBreadcrumbs();

        const auto size = SR_IMMEDIATE_GUI_NS::GetContentRegionAvail();

        if (SR_IMMEDIATE_GUI_NS::BeginChild("Node Editor")) {
            m_backgroundText = m_animationGraph ? "Animator" : "Flux";
            if (m_graphAsset) {
                m_backgroundText += ": ";
                m_backgroundText += m_graphAsset->GetResourcePath().View();
            }
            else if (m_animator && m_animator->GetGameObject()) {
                m_backgroundText += ": embedded in ";
                m_backgroundText += m_animator->GetGameObject()->GetName();
            }
            else if (m_pGraph) {
                m_backgroundText += ": embedded";
            }
            if (!m_openedFunction.empty()) {
                m_backgroundText += " > ";
                m_backgroundText += m_openedFunction.ToStringView();
            }

            if (auto&& pMachine = GetOpenedMachine()) {
                m_machineView.SyncLogicToVisual(*m_nodeGraphEditor, *pMachine, GetOpenedMachineRuntime(), [this]() {
                    BeginGraphChange();
                });
                m_nodeGraphEditor->SetStyleType(SR_IMMEDIATE_GUI_NS::NodeEditorStyleType::StateMachine);
                m_nodeGraphEditor->SetBackgroundText(m_backgroundText);
                m_nodeGraphEditor->SetSize(size);
                m_nodeGraphEditor->Draw();
                m_machineView.SyncVisualToLogic(*pMachine);
            }
            else {
                SyncLogicToVisual();
                m_nodeGraphEditor->SetStyleType(SR_IMMEDIATE_GUI_NS::NodeEditorStyleType::Graph);
                m_nodeGraphEditor->SetBackgroundText(m_backgroundText);
                m_nodeGraphEditor->SetSize(size);
                m_nodeGraphEditor->Draw();
                SyncVisualToLogic();
                ApplyPendingRemoves();
            }

            SR_IMMEDIATE_GUI_NS::EndChild();
        }

        if (m_serializer && !SR_UTILS_NS::Input::Instance().GetKey(SR_UTILS_NS::KeyCode::MouseLeft)) {
            auto&& pEngine = dynamic_cast<EditorGUI*>(GetManager())->GetEngine();
            auto&& cmd = new SR_CORE_NS::Commands::SerializableChange(pEngine, GetCommandRoot(), std::move(m_serializer));
            pEngine->GetCmdManager()->Store(cmd);
            /// редактор меняет узлы по ссылкам в обход методов графа. Сбрасывается только граф на холсте (у машины -
            /// граф её узла): сброс графа позы пересоздал бы весь экземпляр Animator
            if (auto&& pGraph = GetGraph()) {
                pGraph->Invalidate();
            }
        }
    }

    void FluxEditor::ApplyCanvasRequests() {
        /// источник графа у Animator могли сменить в инспекторе
        if (m_animator && m_animator->GetGraph() != m_animationGraph.Get()) {
            InspectAnimator(m_animator);
        }

        /// undo загружает граф аниматора заново, граф позы мог стать другим объектом; открытая машина
        /// находится в нём по тому же идентификатору узла
        if (m_animationGraph && m_pGraph.Get() != m_animationGraph->GetPoseGraph()) {
            m_pGraph = m_animationGraph->GetPoseGraph();
            m_nodeGraphEditor->ClearSelection();
            m_nodeGraphEditor->ResetEditor();
        }

        bool isChanged = false;

        if (m_hasFunctionRequest) {
            m_hasFunctionRequest = false;
            m_openedFunction = m_requestedFunction;
            isChanged = true;
        }

        if (m_requestedDepth != SR_ID_INVALID) {
            if (m_requestedDepth < m_animatorPath.size()) {
                m_animatorPath.resize(m_requestedDepth);
                isChanged = true;
            }
            m_requestedDepth = SR_ID_INVALID;
        }

        if (m_requestedStep != SR_ID_INVALID) {
            m_animatorPath.emplace_back(m_requestedStep);
            m_requestedStep = SR_ID_INVALID;
            isChanged = true;
        }

        if (const uint32_t state = m_machineView.TakeOpenedState(); state != SR_ID_INVALID) {
            m_animatorPath.emplace_back(state);
            isChanged = true;
        }

        /// шаги, которые больше не открывают машину или граф (удалили узел или стейт), отбрасываются
        if (const uint32_t depth = ResolveAnimatorPath().depth; depth < m_animatorPath.size()) {
            m_animatorPath.resize(depth);
            isChanged = true;
        }

        if (isChanged) {
            m_previewCompiled = false;
            m_droppedLinkPin = DroppedLinkPin();
            m_pendingNodeRemoves.clear();
            m_pendingLinkRemoves.clear();
            m_nodeGraphEditor->ClearSelection();
            m_nodeGraphEditor->ResetEditor();
        }
    }

    void FluxEditor::DrawBreadcrumbs() {
        if (m_openedFunction.empty() && m_animatorPath.empty()) {
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::Button("Graph")) {
            OpenFunction(SR_UTILS_NS::StringAtom());
            OpenAnimatorDepth(0);
        }

        if (!m_openedFunction.empty()) {
            SR_IMMEDIATE_GUI_NS::SameLine();
            SR_IMMEDIATE_GUI_NS::Text("> %s", m_openedFunction.c_str());
            return;
        }

        const SR_HTYPES_NS::Function<void(uint32_t, SR_UTILS_NS::StringAtom)> drawStep = [this](const uint32_t depth, const SR_UTILS_NS::StringAtom title) {
            SR_IMMEDIATE_GUI_NS::SameLine();
            SR_IMMEDIATE_GUI_NS::Text(">");
            SR_IMMEDIATE_GUI_NS::SameLine();

            SR_IMMEDIATE_GUI_NS::PushID(static_cast<int32_t>(depth));
            if (SR_IMMEDIATE_GUI_NS::Button(title.c_str())) {
                OpenAnimatorDepth(depth);
            }
            SR_IMMEDIATE_GUI_NS::PopID();
        };

        SR_MAYBE_UNUSED auto&& location = ResolveAnimatorPath(&drawStep);
    }

    void FluxEditor::SyncLogicToVisual() {
        SR_TRACY_ZONE;

        m_nodeGraphEditor->ResetEditor();

        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        m_nodeGraphEditor->SetSomethingChangedCallback([this]() {
            BeginGraphChange();
        });

        m_nodeGraphEditor->SetBackgroundPopupCallback([this](const SR_MATH_NS::FVector2& pos) {
            DrawCreateNodeMenu(pos);
        });

        m_nodeGraphEditor->SetLinkDroppedCallback([this](SR_IMMEDIATE_GUI_NS::PinInstance& pin) {
            OnLinkDropped(pin);
        });

        m_nodeGraphEditor->SetLinkDroppedPopupCallback([this](const SR_MATH_NS::FVector2& pos) {
            DrawLinkDroppedMenu(pos);
        });

        m_nodeGraphEditor->SetNodeDeletedCallback([this](SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
            OnNodeDeleted(node);
        });

        m_nodeGraphEditor->SetLinkDeletedCallback([this](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            OnLinkDeleted(link);
        });

        m_nodeGraphEditor->SetLinkCreatedCallback([this](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            OnLinkCreated(link);
        });

        m_nodeGraphEditor->SetNodeDoubleClickedCallback([this](SR_IMMEDIATE_GUI_NS::NodeInstance& nodeInstance) {
            auto&& pGraph = GetGraph();
            auto&& pNode = pGraph ? pGraph->GetNode(FromUserData(nodeInstance.GetUserData())) : nullptr;
            if (pNode && pNode->GetType() == SR_FLUX_NS::FluxGraphNodeType::CallFunction && m_pGraph->FindFunction(pNode->GetName())) {
                OpenFunction(pNode->GetName());
            }
            auto&& pNative = pNode ? pNode->GetNative().Get() : nullptr;
            const bool isMachine = dynamic_cast<const SR_ANIMATIONS_NS::AnimationStateMachineNode*>(pNative) != nullptr;
            const bool isSubGraph = dynamic_cast<const SR_ANIMATIONS_NS::AnimationSubGraphNode*>(pNative) != nullptr;
            if (m_animationGraph && (isMachine || isSubGraph)) {
                OpenAnimatorStep(pNode->GetId());
            }
        });

        m_nodes.resize(pGraph->GetNodeCount());
        m_layouts.resize(pGraph->GetNodeCount());

        const uint32_t debugGraph = GetDebugGraph(*pGraph);

        for (uint32_t nodeIndex = 0; nodeIndex < pGraph->GetNodeCount(); ++nodeIndex) {
            auto&& pNodeInstance = m_nodeGraphEditor->CreateNode();
            m_nodes[nodeIndex] = pNodeInstance;

            auto&& node = pGraph->GetNodes()[nodeIndex];
            node.SetUserData(pNodeInstance);

            if (!pNodeInstance) {
                continue;
            }

            auto&& layout = m_layouts[nodeIndex];
            BuildFluxNodeLayout(*pGraph, *m_pGraph, node.GetId(), layout);

            pNodeInstance->SetUserData(ToUserData(node.GetId()));
            pNodeInstance->SetPosition(node.GetPosition());
            pNodeInstance->SetTitle(layout.title);
            pNodeInstance->SetActive(m_executedNodes.exists(MakeExecutedNodeKey(debugGraph, node.GetId())));

            for (auto&& pin : layout.inputs) {
                pNodeInstance->AddInputPin(pin.name, SR_IMMEDIATE_GUI_NS::PinTypeInfo(pin.pTypeInfo, pin.isFlow));
            }
            for (auto&& pin : layout.outputs) {
                pNodeInstance->AddOutputPin(pin.name, SR_IMMEDIATE_GUI_NS::PinTypeInfo(pin.pTypeInfo, pin.isFlow));
            }
        }

        m_brokenLinks.clear();
        for (uint32_t linkIndex = 0; linkIndex < pGraph->GetLinks().size(); ++linkIndex) {
            auto&& link = pGraph->GetLinks()[linkIndex];

            auto&& pSourceGraphNode = pGraph->GetNode(link.GetSourceNode());
            auto&& pTargetGraphNode = pGraph->GetNode(link.GetTargetNode());
            if (!pSourceGraphNode || !pTargetGraphNode) {
                SR_WARN("FluxEditor::SyncLogicToVisual() : link {} references an unknown node!", linkIndex);
                continue;
            }

            auto&& pSourceNode = static_cast<SR_IMMEDIATE_GUI_NS::NodeInstance*>(pSourceGraphNode->GetUserData());
            auto&& pTargetNode = static_cast<SR_IMMEDIATE_GUI_NS::NodeInstance*>(pTargetGraphNode->GetUserData());

            if (!pSourceNode || !pTargetNode) {
                continue;
            }

            if (link.GetSourcePin() >= pSourceNode->GetOutputs().size() || link.GetTargetPin() >= pTargetNode->GetInputs().size()) {
                SR_WARN("FluxEditor::SyncLogicToVisual() : link {} references an unknown pin! Link will be broken.", linkIndex);
                m_brokenLinks.emplace_back(link);
                continue;
            }

            if (auto&& pLinkInstance = pSourceNode->LinkTo(pTargetNode, link.GetSourcePin(), link.GetTargetPin())) {
                pLinkInstance->SetUserData(ToUserData(linkIndex));
            }
        }
    }

    void FluxEditor::SyncVisualToLogic() {
        SR_TRACY_ZONE;

        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        for (auto&& node : pGraph->GetNodes()) {
            if (auto&& pNode = static_cast<SR_IMMEDIATE_GUI_NS::NodeInstance*>(node.GetUserData())) {
                node.SetPosition(pNode->GetPosition());
            }
        }

        for (auto&& link : m_brokenLinks) {
            pGraph->RemoveLink(link.GetSourceNode(), link.GetSourcePin(), link.GetTargetNode(), link.GetTargetPin());
        }
    }

    void FluxEditor::OnNodeTypeSelected(const SR_UTILS_NS::StringAtom type, const SR_MATH_NS::FVector2 pos) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        BeginGraphChange();

        SR_FLUX_NS::FluxGraphNode node;
        node.SetType(SR_UTILS_NS::EnumReflector::FromString<SR_FLUX_NS::FluxGraphNodeType>(type));
        node.SetPosition(SR_IMMEDIATE_GUI_NS::NodeEditor::ScreenToCanvas(pos));
        pGraph->AddNode(node);
    }

    void FluxEditor::DrawCreateNodeMenu(const SR_MATH_NS::FVector2& popupPos) {
        if (!GetGraph()) {
            return;
        }

        SR_IMMEDIATE_GUI_NS::InputText("##NodeSearch", &m_createNodeSearch);
        SR_IMMEDIATE_GUI_NS::Separator();

        DrawPaletteItems([this, popupPos](const SR_FLUX_NS::FluxGraphNode& node) {
            AddNodeAt(node, popupPos);
        });
    }

    void FluxEditor::AddNodeAt(const SR_FLUX_NS::FluxGraphNode& node, const SR_MATH_NS::FVector2 pos) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        BeginGraphChange();

        SR_FLUX_NS::FluxGraphNode added = node;
        added.SetPosition(SR_IMMEDIATE_GUI_NS::NodeEditor::ScreenToCanvas(pos));
        SR_MAYBE_UNUSED const uint32_t nodeId = pGraph->AddNode(added);
    }

    void FluxEditor::DrawPaletteItems(const SR_HTYPES_NS::Function<void(const SR_FLUX_NS::FluxGraphNode&)>& onSelected) {
        if (!m_pGraph) {
            return;
        }

        const SR_FLUX_NS::FluxGraphDomain domain = GetCanvasDomain();

        m_paletteItems.clear();

        auto&& addItem = [this](SR_UTILS_NS::StringAtom category, SR_UTILS_NS::StringAtom label, const SR_FLUX_NS::FluxGraphNode& node, const SR_FLUX_NS::FluxNativeNode* pPrototype) {
            if (!m_createNodeSearch.empty() && !SR_UTILS_NS::StringUtils::CheckSearchMatch(m_createNodeSearch, label.ToStringView())) {
                return;
            }
            auto&& item = m_paletteItems.emplace_back();
            item.category = category;
            item.label = label;
            item.node = node;
            item.pPrototype = pPrototype;
        };

        for (auto&& name : SR_UTILS_NS::EnumReflector::GetNames<SR_FLUX_NS::FluxGraphNodeType>()) {
            const auto type = SR_UTILS_NS::EnumReflector::FromString<SR_FLUX_NS::FluxGraphNodeType>(name);
            switch (type) {
                case SR_FLUX_NS::FluxGraphNodeType::Unknown:
                case SR_FLUX_NS::FluxGraphNodeType::Native:
                case SR_FLUX_NS::FluxGraphNodeType::FunctionEntry:
                case SR_FLUX_NS::FluxGraphNodeType::CallFunction:
                    continue;
                case SR_FLUX_NS::FluxGraphNodeType::FunctionReturn:
                    if (m_openedFunction.empty()) {
                        continue;
                    }
                    break;
                default:
                    break;
            }

            SR_FLUX_NS::FluxGraphNode node;
            node.SetType(type);

            /// из вызовов домен Animation допускает только вычисления MathUtils над числами: они перечисляются по методам
            if (type == SR_FLUX_NS::FluxGraphNodeType::Evaluate && domain == SR_FLUX_NS::FluxGraphDomain::Animation) {
                const SR_UTILS_NS::StringAtom object = "MathUtils";
                if (auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(object)) {
                    pMeta->ForEachMethod([&](const SR_UTILS_NS::Reflection::Method& method, uint64_t) {
                        node.SetCallable({ object, method.GetName() });
                        if (SR_FLUX_NS::FluxGraph::IsNodeAllowed(domain, node)) {
                            addItem("Math", method.GetName(), node, nullptr);
                        }
                    });
                }
                continue;
            }

            if (SR_FLUX_NS::FluxGraph::IsNodeAllowed(domain, node)) {
                addItem(GetPaletteCategory(type), name, node, nullptr);
            }
        }

        if (domain == SR_FLUX_NS::FluxGraphDomain::Logic) {
            for (auto&& function : m_pGraph->GetFunctions()) {
                SR_FLUX_NS::FluxGraphNode node;
                node.SetType(SR_FLUX_NS::FluxGraphNodeType::CallFunction);
                node.SetName(function.GetName());
                addItem("Functions", SR_FORMAT("Call {}", function.GetName()), node, nullptr);
            }
        }

        if (!m_isNativePaletteBuilt) {
            m_isNativePaletteBuilt = true;
            auto&& factory = SR_UTILS_NS::Factory::Instance();
            for (auto&& className : factory.GetInheritances(SR_FLUX_NS::FluxNativeNode::GetClassStaticName())) {
                if (factory.IsAbstract(className)) {
                    continue;
                }
                if (auto&& pPrototype = factory.Create<SR_FLUX_NS::FluxNativeNode>(className)) {
                    m_nativePrototypes.emplace_back(pPrototype);
                }
            }
        }

        for (auto&& pPrototype : m_nativePrototypes) {
            if (!pPrototype->SupportsDomain(domain)) {
                continue;
            }
            auto&& category = pPrototype->GetMeta()->GetCategory();
            addItem(category.empty() ? SR_UTILS_NS::StringAtom("Native") : category.front(), pPrototype->GetTitle(), SR_FLUX_NS::FluxGraphNode(), pPrototype.Get());
        }

        auto&& select = [&onSelected](const PaletteItem& item) {
            if (!item.pPrototype) {
                onSelected(item.node);
                return;
            }
            SR_FLUX_NS::FluxGraphNode node;
            node.SetType(SR_FLUX_NS::FluxGraphNodeType::Native);
            node.SetNative(SR_FLUX_NS::FluxNativeNode::Clone(*item.pPrototype));
            onSelected(node);
        };

        /// при поиске совпадения показываются сразу, без подменю
        if (!m_createNodeSearch.empty()) {
            for (auto&& item : m_paletteItems) {
                if (SR_IMMEDIATE_GUI_NS::MenuItem(item.label.c_str())) {
                    select(item);
                }
            }
            return;
        }

        m_paletteCategories.clear();
        for (auto&& item : m_paletteItems) {
            if (m_paletteCategories.find(item.category) == m_paletteCategories.end()) {
                m_paletteCategories.emplace_back(item.category);
            }
        }

        for (auto&& category : m_paletteCategories) {
            if (!SR_IMMEDIATE_GUI_NS::BeginMenu(category.c_str())) {
                continue;
            }
            for (auto&& item : m_paletteItems) {
                if (item.category == category && SR_IMMEDIATE_GUI_NS::MenuItem(item.label.c_str())) {
                    select(item);
                }
            }
            SR_IMMEDIATE_GUI_NS::EndMenu();
        }
    }

    SR_UTILS_NS::StringAtom FluxEditor::GetPaletteCategory(const SR_FLUX_NS::FluxGraphNodeType type) {
        switch (type) {
            case SR_FLUX_NS::FluxGraphNodeType::Event:
                return "Events";
            case SR_FLUX_NS::FluxGraphNodeType::Evaluate:
            case SR_FLUX_NS::FluxGraphNodeType::Invoke:
            case SR_FLUX_NS::FluxGraphNodeType::ReadProperty:
            case SR_FLUX_NS::FluxGraphNodeType::WriteProperty:
                return "Calls";
            case SR_FLUX_NS::FluxGraphNodeType::Constant:
            case SR_FLUX_NS::FluxGraphNodeType::ReadVariable:
            case SR_FLUX_NS::FluxGraphNodeType::WriteVariable:
                return "Values";
            case SR_FLUX_NS::FluxGraphNodeType::FunctionReturn:
                return "Functions";
            default:
                return "Flow";
        }
    }

    void FluxEditor::OnLinkDropped(SR_IMMEDIATE_GUI_NS::PinInstance& pin) {
        m_droppedLinkPin = DroppedLinkPin();

        auto&& pNodeInstance = pin.GetNode();
        if (!pNodeInstance) {
            return;
        }

        m_droppedLinkPin.nodeId = FromUserData(pNodeInstance->GetUserData());
        m_droppedLinkPin.pinIndex = pNodeInstance->GetPinIndex(&pin);
        m_droppedLinkPin.isInput = pin.IsInput();
        m_droppedLinkPin.isFlow = pin.GetType().isFlow;

        /// класс объекта известен по типу выходного пина: сам объект либо Ref на него
        if (auto&& pType = pin.GetType().pType; pType && !pin.IsInput()) {
            if (pType->kind == SR_UTILS_NS::Reflection::TypeKind::Object) {
                m_droppedLinkPin.className = pType->name;
            }
            else if (pType->kind == SR_UTILS_NS::Reflection::TypeKind::SharedPtr && pType->pNext[0]) {
                m_droppedLinkPin.className = pType->pNext[0]->name;
            }
        }
    }

    void FluxEditor::DrawLinkDroppedMenu(const SR_MATH_NS::FVector2& popupPos) {
        auto&& pGraph = GetGraph();
        if (!pGraph || !pGraph->GetNode(m_droppedLinkPin.nodeId)) {
            SR_IMMEDIATE_GUI_NS::CloseCurrentPopup();
            return;
        }

        SR_IMMEDIATE_GUI_NS::InputText("##NodeSearch", &m_createNodeSearch);
        SR_IMMEDIATE_GUI_NS::Separator();

        auto&& isMatch = [this](SR_UTILS_NS::StringView name) {
            return m_createNodeSearch.empty() || SR_UTILS_NS::StringUtils::CheckSearchMatch(m_createNodeSearch, name);
        };

        /// свойства и методы объектов сцены есть только в домене Logic
        const bool isLogic = m_pGraph && GetCanvasDomain() == SR_FLUX_NS::FluxGraphDomain::Logic;
        auto&& pMeta = m_droppedLinkPin.isFlow || !isLogic ? nullptr : SR_UTILS_NS::Factory::Instance().GetType(m_droppedLinkPin.className);
        if (pMeta) {
            pMeta->ForEachProperty([&](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
                if (!isMatch(property.GetName().ToStringView())) {
                    return;
                }
                if (SR_IMMEDIATE_GUI_NS::MenuItem(SR_FORMAT("Get {}", property.GetName()).c_str())) {
                    SR_FLUX_NS::FluxGraphNode node;
                    node.SetType(SR_FLUX_NS::FluxGraphNodeType::ReadProperty);
                    node.SetCallable({ m_droppedLinkPin.className, property.GetName() });
                    CreateNodeFromDroppedLink(node, popupPos);
                }
                if (property.IsReadOnly()) {
                    return;
                }
                if (SR_IMMEDIATE_GUI_NS::MenuItem(SR_FORMAT("Set {}", property.GetName()).c_str())) {
                    SR_FLUX_NS::FluxGraphNode node;
                    node.SetType(SR_FLUX_NS::FluxGraphNodeType::WriteProperty);
                    node.SetCallable({ m_droppedLinkPin.className, property.GetName() });
                    CreateNodeFromDroppedLink(node, popupPos);
                }
            });

            pMeta->ForEachMethod([&](const SR_UTILS_NS::Reflection::Method& method, uint64_t) {
                if (!isMatch(method.GetName().ToStringView())) {
                    return;
                }
                if (SR_IMMEDIATE_GUI_NS::MenuItem(SR_FORMAT("{}()", method.GetName()).c_str())) {
                    SR_FLUX_NS::FluxGraphNode node;
                    node.SetType(method.IsEvaluate() ? SR_FLUX_NS::FluxGraphNodeType::Evaluate : SR_FLUX_NS::FluxGraphNodeType::Invoke);
                    node.SetCallable({ m_droppedLinkPin.className, method.GetName() });
                    CreateNodeFromDroppedLink(node, popupPos);
                }
            });

            SR_IMMEDIATE_GUI_NS::Separator();
        }

        DrawPaletteItems([this, popupPos](const SR_FLUX_NS::FluxGraphNode& node) {
            CreateNodeFromDroppedLink(node, popupPos);
        });
    }

    void FluxEditor::CreateNodeFromDroppedLink(const SR_FLUX_NS::FluxGraphNode& node, const SR_MATH_NS::FVector2 pos) {
        auto&& pGraph = GetGraph();
        if (!pGraph || !pGraph->GetNode(m_droppedLinkPin.nodeId)) {
            return;
        }

        BeginGraphChange();

        const uint32_t nodeId = pGraph->AddNode(node);
        pGraph->GetNode(nodeId)->SetPosition(SR_IMMEDIATE_GUI_NS::NodeEditor::ScreenToCanvas(pos));

        /// у нового узла ищется первый пин противоположного направления того же вида (flow/данные)
        FluxNodeLayout layout;
        BuildFluxNodeLayout(*pGraph, *m_pGraph, nodeId, layout);

        auto&& pins = m_droppedLinkPin.isInput ? layout.outputs : layout.inputs;
        uint32_t newPin = SR_UINT32_MAX;
        for (uint32_t i = 0; i < pins.size(); ++i) {
            if (pins[i].isFlow == m_droppedLinkPin.isFlow) {
                newPin = i;
                break;
            }
        }

        if (newPin != SR_UINT32_MAX) {
            SR_FLUX_NS::FluxGraphLink link;
            if (m_droppedLinkPin.isInput) {
                link.SetSourceNode(nodeId);
                link.SetSourcePin(newPin);
                link.SetTargetNode(m_droppedLinkPin.nodeId);
                link.SetTargetPin(m_droppedLinkPin.pinIndex);
                /// входной пин данных принимает только одно значение
                if (!m_droppedLinkPin.isFlow) {
                    pGraph->RemoveInputLink(m_droppedLinkPin.nodeId, m_droppedLinkPin.pinIndex);
                }
            }
            else {
                link.SetSourceNode(m_droppedLinkPin.nodeId);
                link.SetSourcePin(m_droppedLinkPin.pinIndex);
                link.SetTargetNode(nodeId);
                link.SetTargetPin(newPin);
                /// поток исполнения может уходить из выходного пина только в один узел
                if (m_droppedLinkPin.isFlow) {
                    pGraph->RemoveOutputLink(m_droppedLinkPin.nodeId, m_droppedLinkPin.pinIndex);
                }
            }
            pGraph->AddLink(link);
        }

        m_droppedLinkPin = DroppedLinkPin();
        SR_IMMEDIATE_GUI_NS::CloseCurrentPopup();
    }

    void FluxEditor::OnNodeDeleted(SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        const uint32_t nodeId = FromUserData(node.GetUserData());
        if (pGraph->GetNode(nodeId)) {
            m_pendingNodeRemoves.emplace_back(nodeId);
        }
    }

    void FluxEditor::OnLinkDeleted(SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        const uint32_t linkIndex = FromUserData(link.GetUserData());
        if (linkIndex < pGraph->GetLinks().size()) {
            m_pendingLinkRemoves.emplace_back(pGraph->GetLinks()[linkIndex]);
        }
    }

    void FluxEditor::ApplyPendingRemoves() {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            m_pendingNodeRemoves.clear();
            m_pendingLinkRemoves.clear();
            return;
        }

        for (auto&& link : m_pendingLinkRemoves) {
            pGraph->RemoveLink(link.GetSourceNode(), link.GetSourcePin(), link.GetTargetNode(), link.GetTargetPin());
        }
        m_pendingLinkRemoves.clear();

        for (auto&& nodeId : m_pendingNodeRemoves) {
            if (pGraph->GetNode(nodeId)) {
                pGraph->RemoveNode(nodeId);
            }
        }
        m_pendingNodeRemoves.clear();
    }

    void FluxEditor::OnLinkCreated(SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        auto&& pInputPin = link.GetInputPin();
        auto&& pOutputPin = link.GetOutputPin();

        if (!pInputPin || !pOutputPin) {
            return;
        }

        auto&& pTargetNodeInstance = pInputPin->GetNode();
        auto&& pSourceNodeInstance = pOutputPin->GetNode();

        const uint32_t targetNode = FromUserData(pTargetNodeInstance->GetUserData());
        const uint32_t sourceNode = FromUserData(pSourceNodeInstance->GetUserData());

        if (!pGraph->GetNode(targetNode) || !pGraph->GetNode(sourceNode)) {
            return;
        }

        const uint32_t targetPin = pTargetNodeInstance->GetPinIndex(pInputPin);
        const uint32_t sourcePin = pSourceNodeInstance->GetPinIndex(pOutputPin);

        /// входной пин данных принимает только одно значение, а вот входной flow-пин принимает
        /// сколько угодно связей - это и есть точка слияния ветвей исполнения
        if (!pInputPin->GetType().isFlow) {
            pGraph->RemoveInputLink(targetNode, targetPin);
        }

        /// поток исполнения может уходить из выходного пина только в один узел
        if (pOutputPin->GetType().isFlow) {
            pGraph->RemoveOutputLink(sourceNode, sourcePin);
        }

        SR_FLUX_NS::FluxGraphLink graphLink;
        graphLink.SetSourceNode(sourceNode);
        graphLink.SetSourcePin(sourcePin);
        graphLink.SetTargetNode(targetNode);
        graphLink.SetTargetPin(targetPin);

        pGraph->AddLink(graphLink);
    }

    /// ================================================ Панель свойств =================================================

    SR_FLUX_NS::FluxGraphNode* FluxEditor::GetSelectedNode() const {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return nullptr;
        }

        auto&& selectedNodes = m_nodeGraphEditor->GetSelectedNodes();
        if (selectedNodes.size() != 1) {
            return nullptr;
        }

        return pGraph->GetNode(FromUserData(selectedNodes.front()->GetUserData()));
    }

    void FluxEditor::DrawGraphPreviewCode() {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        if (GetCanvasDomain() != SR_FLUX_NS::FluxGraphDomain::Logic) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "The graph is executed by its domain backend, it has no IR.");
            return;
        }

        if (!m_previewCompiled) {
            m_previewCompiled = true;
            /// тело функции компилируется только в составе графа-владельца
            auto&& pRoot = pGraph->GetOwner() ? pGraph->GetOwner() : pGraph;
            if (auto&& program = pRoot->Compile()) {
                program->SaveToString(m_previewCode);
                SR_UTILS_NS::StringUtils::Instance().SplitView(m_previewCode, "\n", m_previewCodeLines);
            }
            else {
                m_previewCodeLines.clear();
                m_previewCodeLines.emplace_back("Compilation failed!");
            }
        }

        if (SR_IMMEDIATE_GUI_NS::Button("Copy to clipboard")) {
            SR_PLATFORM_NS::TextToClipboard(m_previewCode);
        }

        for (auto&& line : m_previewCodeLines) {
            m_previewLine = line;
            SR_IMMEDIATE_GUI_NS::Text("%s", m_previewLine.c_str());
        }
    }

    void FluxEditor::DrawInspectPanel() {
        if (!m_pGraph) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Open a flux graph to start editing.");
            return;
        }

        if (m_skipInspect) {
            m_skipInspect = false;
            return;
        }

        SR_IMMEDIATE_GUI_NS::PushStyleVar(SR_IMMEDIATE_GUI_NS::StyleVar::FrameRounding, 0.0f);
        SR_IMMEDIATE_GUI_NS::PushStyleVar(SR_IMMEDIATE_GUI_NS::StyleVar::ItemSpacing, SR_MATH_NS::FVector2());

        if (SR_IMMEDIATE_GUI_NS::BeginTabBar("InspectorTabs")) {
            if (SR_IMMEDIATE_GUI_NS::BeginTabItem("Inspector")) {
                DrawLiveParameters();
                if (auto&& pMachine = GetOpenedMachine()) {
                    if (auto&& pObject = m_machineView.GetSelectedObject(*m_nodeGraphEditor)) {
                        DrawObjectProperties(*pObject);
                        if (auto&& pTransition = dynamic_cast<SR_ANIMATIONS_NS::AnimationStateTransition*>(pObject)) {
                            DrawTransitionRule(*pMachine, *pTransition);
                        }
                    }
                    else {
                        SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Select a state or a transition to edit its properties.");
                        SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Double click a sub state machine or a graph state to open it.");
                    }
                }
                else if (auto&& pNode = GetSelectedNode()) {
                    DrawNodeInspector(*pNode);
                }
                else {
                    DrawGraphInspector();
                }
                SR_IMMEDIATE_GUI_NS::EndTabItem();
            }
            if (SR_IMMEDIATE_GUI_NS::BeginTabItem("Preview code")) {
                DrawGraphPreviewCode();
                SR_IMMEDIATE_GUI_NS::EndTabItem();
            }
            SR_IMMEDIATE_GUI_NS::EndTabBar();
        }

        SR_IMMEDIATE_GUI_NS::PopStyleVar(2);
    }

    void FluxEditor::DrawNodeInspector(SR_FLUX_NS::FluxGraphNode& node) {
        SR_IMMEDIATE_GUI_NS::Text("Node properties");
        SR_IMMEDIATE_GUI_NS::Separator();

        const auto type = node.GetType();

        SR_IMMEDIATE_GUI_NS::Text("Type: %s", SR_UTILS_NS::EnumReflector::ToStringAtom(type).c_str());

        if (HasName(type) && !IsVariableNode(type)) {
            m_nameBuffer = node.GetName();
            if (SR_IMMEDIATE_GUI_NS::InputText("Name", &m_nameBuffer)) {
                node.SetName(SR_UTILS_NS::StringAtom(m_nameBuffer));
            }
        }

        if (IsVariableNode(type)) {
            DrawVariableSelector(node);
        }

        if (HasCallable(type)) {
            DrawCallableInspector(node);
        }

        if (type == SR_FLUX_NS::FluxGraphNodeType::Constant) {
            DrawConstantInspector(node);
        }
        else if (type == SR_FLUX_NS::FluxGraphNodeType::Cast) {
            DrawCastInspector(node);
        }
        else if (type == SR_FLUX_NS::FluxGraphNodeType::ReadProperty || type == SR_FLUX_NS::FluxGraphNodeType::WriteProperty) {
            DrawPropertyInspector(node);
        }
        else if (type == SR_FLUX_NS::FluxGraphNodeType::Native) {
            if (auto&& pNative = node.GetNative()) {
                auto&& native = *const_cast<SR_FLUX_NS::FluxNativeNode*>(pNative.Get());
                SR_IMMEDIATE_GUI_NS::Text("Class: %s", native.GetMeta()->GetFactoryName().c_str());
                DrawParameterSelector(native);
                if (auto&& pBlendSpace = dynamic_cast<SR_ANIMATIONS_NS::AnimationBlendSpaceNode*>(&native)) {
                    /// живой рантайм есть только у узлов корневого графа позы
                    auto&& pInstance = m_animator && m_animatorPath.empty() ? m_animator->GetGraphInstance() : nullptr;
                    auto&& pRuntime = pInstance ? dynamic_cast<const SR_ANIMATIONS_NS::AnimationBlendSpaceRuntime*>(pInstance->FindNodeRuntime(node.GetId())) : nullptr;
                    m_blendSpaceView.Draw(*pBlendSpace, pRuntime, [this]() {
                        BeginGraphChange();
                    });
                }
                DrawObjectProperties(native);
                if (m_animationGraph && dynamic_cast<SR_ANIMATIONS_NS::AnimationStateMachineNode*>(&native)) {
                    SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Double click the node to open the state machine.");
                }
                if (m_animationGraph && dynamic_cast<SR_ANIMATIONS_NS::AnimationSubGraphNode*>(&native)) {
                    SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Double click the node to open its graph. Input Pose nodes inside read the node inputs.");
                }
            }
            else {
                SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Native class is not found!");
            }
        }
        else if (type == SR_FLUX_NS::FluxGraphNodeType::CallFunction && m_pGraph) {
            if (SR_IMMEDIATE_GUI_NS::BeginCombo("Function", node.GetName().c_str())) {
                for (auto&& function : m_pGraph->GetFunctions()) {
                    if (SR_IMMEDIATE_GUI_NS::Selectable(function.GetName().c_str(), function.GetName() == node.GetName())) {
                        BeginGraphChange();
                        node.SetName(function.GetName());
                    }
                }
                SR_IMMEDIATE_GUI_NS::EndCombo();
            }
            if (!m_pGraph->FindFunction(node.GetName())) {
                SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Function is not found!");
            }
            else {
                SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Double click the node to open the function.");
            }
        }
        else if (type == SR_FLUX_NS::FluxGraphNodeType::FunctionEntry || type == SR_FLUX_NS::FluxGraphNodeType::FunctionReturn) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Inputs and outputs are edited in the function inspector (clear the selection).");
        }
    }

    void FluxEditor::DrawParameterSelector(SR_FLUX_NS::FluxNativeNode& native) {
        auto&& pGetParameter = dynamic_cast<SR_ANIMATIONS_NS::AnimationGetParameterNode*>(&native);
        if (!pGetParameter || !m_animationGraph) {
            return;
        }

        if (!SR_IMMEDIATE_GUI_NS::BeginCombo("Parameter", pGetParameter->GetParameter().c_str())) {
            return;
        }

        for (auto&& parameter : m_animationGraph->GetParameters()) {
            if (SR_IMMEDIATE_GUI_NS::Selectable(parameter.name.c_str(), parameter.name == pGetParameter->GetParameter())) {
                BeginGraphChange();
                pGetParameter->SetParameter(parameter.name, parameter.type);
            }
        }

        SR_IMMEDIATE_GUI_NS::EndCombo();
    }

    void FluxEditor::DrawLiveParameters() {
        if (!m_animator || !m_animator->GetGraphInstance() || !m_animationGraph || !m_pGraph) {
            return;
        }

        if (!SR_IMMEDIATE_GUI_NS::CollapsingHeader("Live parameters", SR_IMMEDIATE_GUI_NS::TreeNodeFlags::DefaultOpen)) {
            return;
        }

        for (auto&& parameter : m_animationGraph->GetParameters()) {
            switch (parameter.type) {
                case SR_ANIMATIONS_NS::AnimationParameterType::Bool: {
                    bool value = m_animator->GetBool(parameter.name).value_or(false);
                    if (SR_IMMEDIATE_GUI_NS::Checkbox(parameter.name.c_str(), &value)) {
                        m_animator->SetBool(parameter.name, value);
                    }
                    break;
                }
                case SR_ANIMATIONS_NS::AnimationParameterType::Int: {
                    int32_t value = m_animator->GetInt(parameter.name).value_or(0);
                    if (SR_IMMEDIATE_GUI_NS::InputInt(parameter.name.c_str(), &value)) {
                        m_animator->SetInt(parameter.name, value);
                    }
                    break;
                }
                case SR_ANIMATIONS_NS::AnimationParameterType::Float: {
                    float_t value = m_animator->GetFloat(parameter.name).value_or(0.f);
                    if (SR_IMMEDIATE_GUI_NS::DragFloat(parameter.name.c_str(), &value, 0.01f)) {
                        m_animator->SetFloat(parameter.name, value);
                    }
                    break;
                }
                case SR_ANIMATIONS_NS::AnimationParameterType::Trigger: {
                    const bool isSet = m_animator->GetBool(parameter.name).value_or(false);
                    if (SR_IMMEDIATE_GUI_NS::Button(parameter.name.c_str())) {
                        m_animator->SetTrigger(parameter.name);
                    }
                    if (isSet) {
                        SR_IMMEDIATE_GUI_NS::SameLine();
                        SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "set");
                    }
                    break;
                }
                default:
                    break;
            }
        }

        DrawLiveSlots();

        SR_IMMEDIATE_GUI_NS::Separator();
    }

    void FluxEditor::DrawLiveSlots() {
        m_liveSlots.clear();
        for (auto&& node : m_pGraph->GetNodes()) {
            auto&& pSlot = dynamic_cast<const SR_ANIMATIONS_NS::AnimationSlotNode*>(node.GetNative().Get());
            if (pSlot && std::find(m_liveSlots.begin(), m_liveSlots.end(), pSlot->GetSlotName()) == m_liveSlots.end()) {
                m_liveSlots.emplace_back(pSlot->GetSlotName());
            }
        }

        if (m_liveSlots.empty()) {
            return;
        }

        SR_IMMEDIATE_GUI_NS::Separator();

        if (SR_IMMEDIATE_GUI_NS::Button("Clip...")) {
            auto&& path = SR_UTILS_NS::FileDialog::Instance().OpenDialog(SR_UTILS_NS::ResourceManager::Instance().GetResPath(), { { "Animation", "animation" } });
            if (!path.IsEmpty()) {
                SR_UTILS_NS::VFS::Instance().UnResolvePath(path);
                path = path.RemoveSubPath(SR_UTILS_NS::ResourceManager::Instance().GetCachePath());
                m_oneShotClip = path.RemoveSubPath(SR_UTILS_NS::ResourceManager::Instance().GetResPath());
            }
        }
        SR_IMMEDIATE_GUI_NS::SameLine();
        SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "%s", m_oneShotClip.IsEmpty() ? "Pick a clip to play in a slot" : m_oneShotClip.c_str());

        for (auto&& slotName : m_liveSlots) {
            SR_IMMEDIATE_GUI_NS::PushID(slotName.c_str());

            if (!m_oneShotClip.IsEmpty() && SR_IMMEDIATE_GUI_NS::Button("Play")) {
                m_animator->PlayOneShot(slotName, m_oneShotClip);
            }
            SR_IMMEDIATE_GUI_NS::SameLine();
            if (SR_IMMEDIATE_GUI_NS::Button("Stop")) {
                m_animator->StopSlot(slotName);
            }
            SR_IMMEDIATE_GUI_NS::SameLine();
            SR_IMMEDIATE_GUI_NS::Text("Slot %s%s", slotName.c_str(), m_animator->IsSlotPlaying(slotName) ? " (playing)" : "");

            SR_IMMEDIATE_GUI_NS::PopID();
        }
    }

    void FluxEditor::DrawObjectProperties(SR_UTILS_NS::SRClass& object) {
        if (!m_propertyDrawer) {
            m_propertyDrawer = SRNew<ObjectPropertyDrawer>();
        }

        SR_UTILS_NS::Reflection::Value value = SR_UTILS_NS::Reflection::Value::CreateRef(object);

        PropertyDrawerContext context(&value);
        context.pEditor = dynamic_cast<EditorGUI*>(GetManager());

        const float_t lineHeight = SR_IMMEDIATE_GUI_NS::GetFontSize() + SR_IMMEDIATE_GUI_NS::GetFramePadding().y * 2.0f;
        const float_t windowWidth = SR_IMMEDIATE_GUI_NS::GetWindowSize().x;
        context.lineHeight = lineHeight;
        context.fieldHeight = lineHeight;
        context.axisButtonWidth = lineHeight;
        context.spaceWidth = windowWidth;
        context.fieldTitleWidth = windowWidth * 0.33f;
        context.fieldWidth = windowWidth * 0.67f;
        context.noHeader = true;
        context.openedByDefault = true;
        context.pOwner = &object;
        context.pUID = &object;
        context.onBeforeChangeCallback = [this](bool) {
            BeginGraphChange();
        };
        m_propertyDrawer->Draw(context);
    }

    void FluxEditor::DrawFunctionsInspector(SR_FLUX_NS::FluxGraph& root) {
        SR_IMMEDIATE_GUI_NS::Separator();
        SR_IMMEDIATE_GUI_NS::Text("Functions");
        SR_IMMEDIATE_GUI_NS::Separator();

        SR_UTILS_NS::StringAtom functionToRemove;

        for (auto&& function : root.GetFunctions()) {
            SR_IMMEDIATE_GUI_NS::PushID(function.GetName().c_str());
            if (SR_IMMEDIATE_GUI_NS::Button("X")) {
                functionToRemove = function.GetName();
            }
            SR_IMMEDIATE_GUI_NS::SameLine();
            if (SR_IMMEDIATE_GUI_NS::Button("Open")) {
                OpenFunction(function.GetName());
            }
            SR_IMMEDIATE_GUI_NS::SameLine();
            SR_IMMEDIATE_GUI_NS::Text("%s", function.GetName().c_str());
            SR_IMMEDIATE_GUI_NS::PopID();
        }

        if (!functionToRemove.empty()) {
            BeginGraphChange();
            root.RemoveFunction(functionToRemove);
        }

        SR_IMMEDIATE_GUI_NS::InputText("##NewFunction", &m_newFunctionName);
        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::Button("Add Function") && !m_newFunctionName.empty()) {
            const SR_UTILS_NS::StringAtom name(m_newFunctionName);
            if (root.FindFunction(name)) {
                SR_WARN("FluxEditor::DrawFunctionsInspector() : function \"{}\" already exists!", name);
            }
            else {
                BeginGraphChange();
                root.AddFunction(name);
                m_newFunctionName.clear();
            }
        }
    }

    void FluxEditor::DrawPropertyInspector(SR_FLUX_NS::FluxGraphNode& node) {
        /// класс объекта хранится в callable.object, имя свойства - в callable.function
        const auto callable = node.GetCallable();

        m_objectBuffer = callable.object;
        if (SR_IMMEDIATE_GUI_NS::InputText("Class", &m_objectBuffer)) {
            node.SetCallable({ SR_UTILS_NS::StringAtom(m_objectBuffer), callable.function });
        }

        auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(node.GetCallable().object);
        if (!pMeta) {
            m_functionBuffer = callable.function;
            if (SR_IMMEDIATE_GUI_NS::InputText("Property", &m_functionBuffer)) {
                node.SetCallable({ node.GetCallable().object, SR_UTILS_NS::StringAtom(m_functionBuffer) });
            }
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Unknown class \"%s\"!", node.GetCallable().object.c_str());
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::BeginCombo("Property", callable.function.c_str())) {
            pMeta->ForEachProperty([&](const SR_UTILS_NS::Reflection::Property& property, uint64_t) {
                if (SR_IMMEDIATE_GUI_NS::Selectable(property.GetName().c_str(), property.GetName() == callable.function)) {
                    node.SetCallable({ node.GetCallable().object, property.GetName() });
                }
            });
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        if (!node.GetCallable().function.empty() && !pMeta->FindProperty(node.GetCallable().function)) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Property is not found!");
        }
    }

    void FluxEditor::DrawCastInspector(SR_FLUX_NS::FluxGraphNode& node) {
        /// целевой тип каста хранится в имени узла
        m_castTypeBuffer = node.GetName();
        if (SR_IMMEDIATE_GUI_NS::InputText("Target type", &m_castTypeBuffer)) {
            node.SetName(SR_UTILS_NS::StringAtom(m_castTypeBuffer));
        }

        if (node.GetName().empty()) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Target type is not specified!");
            return;
        }

        if (!SR_UTILS_NS::Factory::Instance().GetType(node.GetName())) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Unknown class \"%s\"!", node.GetName().c_str());
            return;
        }

        SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "On success the flow goes to \"Exec\", otherwise to \"Cast Failed\".");
    }

    void FluxEditor::DrawCallableInspector(SR_FLUX_NS::FluxGraphNode& node) {
        const auto callable = node.GetCallable();

        m_objectBuffer = callable.object;
        if (SR_IMMEDIATE_GUI_NS::InputText("Object", &m_objectBuffer)) {
            node.SetCallable({ SR_UTILS_NS::StringAtom(m_objectBuffer), callable.function });
        }

        auto&& pMeta = SR_UTILS_NS::Factory::Instance().GetType(node.GetCallable().object);
        if (!pMeta) {
            m_functionBuffer = callable.function;
            if (SR_IMMEDIATE_GUI_NS::InputText("Function", &m_functionBuffer)) {
                node.SetCallable({ node.GetCallable().object, SR_UTILS_NS::StringAtom(m_functionBuffer) });
            }
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Unknown class \"%s\"!", node.GetCallable().object.c_str());
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::BeginCombo("Function", callable.function.c_str())) {
            const SR_FLUX_NS::FluxGraphDomain domain = m_pGraph ? GetCanvasDomain() : SR_FLUX_NS::FluxGraphDomain::Logic;
            pMeta->ForEachMethod([&](const SR_UTILS_NS::Reflection::Method& method, uint64_t) {
                SR_FLUX_NS::FluxGraphNode candidate = node;
                candidate.SetCallable({ node.GetCallable().object, method.GetName() });
                if (!SR_FLUX_NS::FluxGraph::IsNodeAllowed(domain, candidate)) {
                    return;
                }
                if (SR_IMMEDIATE_GUI_NS::Selectable(method.GetName().c_str(), method.GetName() == callable.function)) {
                    BeginGraphChange();
                    node.SetCallable({ node.GetCallable().object, method.GetName() });
                }
            });
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        if (auto&& pMethod = node.GetCallable().FindMethodMeta()) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Arguments: %u, returns: %s",
                pMethod->GetParamsCount(), pMethod->HasReturn() ? "yes" : "no"
            );
        }
        else if (!node.GetCallable().function.empty()) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Method is not found!");
        }
    }

    void FluxEditor::DrawVariableSelector(SR_FLUX_NS::FluxGraphNode& node) {
        auto&& pGraph = const_cast<SR_FLUX_NS::FluxGraph*>(m_pGraph.Get());
        if (!pGraph) {
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::BeginCombo("Variable", node.GetName().c_str())) {
            for (auto&& [name, value] : pGraph->GetVariables()) {
                if (SR_IMMEDIATE_GUI_NS::Selectable(name.c_str(), name == node.GetName())) {
                    node.SetName(name);
                }
            }
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        if (pGraph->GetVariables().count(node.GetName()) == 0) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_ERROR_COLOR, "Variable is not declared in the graph!");
        }
    }

    void FluxEditor::DrawConstantInspector(SR_FLUX_NS::FluxGraphNode& node) {
        auto&& constant = node.GetConstantMutable();

        const float_t lineHeight = SR_IMMEDIATE_GUI_NS::GetFontSize() + SR_IMMEDIATE_GUI_NS::GetFramePadding().y * 2.0f;
        const float_t windowWidth = SR_IMMEDIATE_GUI_NS::GetWindowSize().x;

        PropertyDrawerContext context(&constant);
        context.openedByDefault = true;
        context.lineHeight = lineHeight;
        context.axisButtonWidth = context.lineHeight;
        context.spaceWidth = windowWidth;
        context.fieldHeight = lineHeight;
        context.fieldTitleWidth = windowWidth * 0.3f;
        context.fieldWidth = windowWidth * 0.7f;
        context.noHeader = true;

        context.onBeforeChangeCallback = [this](bool) {
            BeginGraphChange();
        };
        m_valueDrawers.back()->Draw(context);
    }

    void FluxEditor::OnKeyDown(const SR_UTILS_NS::KeyboardInputData* data) {
        auto&& pGraph = GetGraph();
        if (!pGraph) {
            return;
        }

        switch (data->GetKeyCode()) {
            case SR_UTILS_NS::KeyCode::C: {
                if (IsKeyPressed(SR_UTILS_NS::KeyCode::LCtrl)) {
                    CopySelectedNodes();
                }
                break;
            }
            case SR_UTILS_NS::KeyCode::V: {
                if (IsKeyPressed(SR_UTILS_NS::KeyCode::LCtrl)) {
                    PasteNodes();
                }
                break;
            }
            default:
                break;
        }

        Super::OnKeyDown(data);
    }

    void FluxEditor::CopySelectedNodes() {
        auto&& pGraph = GetGraph();
        if (!pGraph || !m_nodeGraphEditor) {
            return;
        }

        SR_UTILS_NS::Vector<const SR_FLUX_NS::FluxGraphNode*> selectedNodes;

        for (auto&& pNodeInstance : m_nodeGraphEditor->GetSelectedNodes()) {
            if (auto&& pNode = pGraph->GetNode(FromUserData(pNodeInstance->GetUserData()))) {
                selectedNodes.emplace_back(pNode);
            }
        }

        SR_FLUX_NS::FluxGraphClipboard::Copy(*pGraph, selectedNodes);
    }

    void FluxEditor::PasteNodes() {
        auto&& pGraph = GetGraph();
        if (!pGraph || !m_nodeGraphEditor || !SR_FLUX_NS::FluxGraphClipboard::HasData()) {
            return;
        }

        const bool hadSerializer = m_serializer != nullptr;
        BeginGraphChange();

        /// центр вставляемой группы попадает под курсор
        const auto pastePosition = m_nodeGraphEditor->ScreenToCanvas(SR_IMMEDIATE_GUI_NS::GetMousePos());

        if (SR_FLUX_NS::FluxGraphClipboard::Paste(*pGraph, pastePosition).empty()) {
            if (!hadSerializer) {
                m_serializer.reset();
            }
            return;
        }

        /// выделение указывает на узлы, существовавшие до вставки, поэтому сбрасывается
        m_nodeGraphEditor->ClearSelection();
        m_previewCompiled = false;
    }

    void FluxEditor::DrawGraphInspector() {
        auto&& pGraph = const_cast<SR_FLUX_NS::FluxGraph*>(m_pGraph.Get());
        if (!pGraph) {
            return;
        }

        if (!m_openedFunction.empty()) {
            for (auto&& function : pGraph->GetFunctions()) {
                if (function.GetName() != m_openedFunction) {
                    continue;
                }
                SR_IMMEDIATE_GUI_NS::Text("Function signature");
                SR_IMMEDIATE_GUI_NS::Separator();
                DrawObjectProperties(function);
                SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Renaming the function does not update its calls.");
                SR_IMMEDIATE_GUI_NS::Separator();
            }
        }
        else if (m_animationGraph) {
            SR_IMMEDIATE_GUI_NS::Text("Animator parameters");
            SR_IMMEDIATE_GUI_NS::Separator();
            DrawObjectProperties(*m_animationGraph);
            SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Double click a State Machine or Sub-graph node to open it.");
            SR_IMMEDIATE_GUI_NS::Separator();

            SR_IMMEDIATE_GUI_NS::Text("Event graph");
            if (!m_animationGraph->GetEventGraph()) {
                SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Logic graph run by the Animator every frame before the pose (Start, Update events).");
                if (SR_IMMEDIATE_GUI_NS::Button("Create event graph")) {
                    BeginGraphChange();
                    m_animationGraph->CreateEventGraph();
                    OpenAnimatorDepth(0);
                    OpenAnimatorStep(EventGraphStep);
                }
            }
            else if (m_animatorPath.empty()) {
                if (SR_IMMEDIATE_GUI_NS::Button("Open event graph")) {
                    OpenAnimatorStep(EventGraphStep);
                }
                SR_IMMEDIATE_GUI_NS::SameLine();
                if (SR_IMMEDIATE_GUI_NS::Button("Remove event graph")) {
                    BeginGraphChange();
                    m_animationGraph->RemoveEventGraph();
                }
            }
            else {
                SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "AnimationUtils.GetActiveAnimator gives the Animator running this graph.");
            }
            SR_IMMEDIATE_GUI_NS::Separator();
        }
        else if (SR_IMMEDIATE_GUI_NS::BeginCombo("Domain", SR_UTILS_NS::EnumReflector::ToStringAtom(pGraph->GetDomain()).c_str())) {
            for (auto&& name : SR_UTILS_NS::EnumReflector::GetNames<SR_FLUX_NS::FluxGraphDomain>()) {
                const auto domain = SR_UTILS_NS::EnumReflector::FromString<SR_FLUX_NS::FluxGraphDomain>(name);
                if (SR_IMMEDIATE_GUI_NS::Selectable(name.c_str(), domain == pGraph->GetDomain())) {
                    BeginGraphChange();
                    pGraph->SetDomain(domain);
                }
            }
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }

        /// у вложенных графов аниматора (Event Graph, правила, подграфы) свои переменные
        if (m_animationGraph && m_openedFunction.empty()) {
            if (auto&& pCanvasGraph = GetGraph()) {
                pGraph = pCanvasGraph;
            }
        }

        SR_IMMEDIATE_GUI_NS::Text("Graph variables");
        SR_IMMEDIATE_GUI_NS::Separator();

        SR_UTILS_NS::StringAtom variableToRemove;

        uint32_t index = 0;
        for (auto&& [name, value] : pGraph->GetVariables()) {
            SR_IMMEDIATE_GUI_NS::PushID(name.c_str());

            if (SR_IMMEDIATE_GUI_NS::Button("X")) {
                variableToRemove = name;
            }
            SR_IMMEDIATE_GUI_NS::SameLine();

            const float_t windowWidth = SR_IMMEDIATE_GUI_NS::GetWindowSize().x;

            if (SR_IMMEDIATE_GUI_NS::CollapsingHeader(name.c_str(), SR_IMMEDIATE_GUI_NS::TreeNodeFlags::None)) {
                const float_t lineHeight = SR_IMMEDIATE_GUI_NS::GetFontSize() + SR_IMMEDIATE_GUI_NS::GetFramePadding().y * 2.0f;
                SR_IMMEDIATE_GUI_NS::Dummy(SR_MATH_NS::FVector2(windowWidth * 0.1f, 0.0f));
                SR_IMMEDIATE_GUI_NS::SameLine();
                SR_IMMEDIATE_GUI_NS::BeginGroup();
                const float_t groupWidth = windowWidth * 0.9f;

                PropertyDrawerContext context(&value);
                context.openedByDefault = true;
                context.lineHeight = lineHeight;
                context.customDisplayName = name;
                context.axisButtonWidth = context.lineHeight;
                context.spaceWidth = groupWidth;
                context.fieldHeight = lineHeight;
                context.fieldTitleWidth = groupWidth * 0.3f;
                context.fieldWidth = groupWidth * 0.7f;
                context.noHeader = true;

                context.onBeforeChangeCallback = [this](bool) {
                    BeginGraphChange();
                };
                if (m_valueDrawers.size() <= index) {
                    m_valueDrawers.resize(index + 1);
                }
                if (!m_valueDrawers[index]) {
                    m_valueDrawers[index] = new ValuePropertyDrawer();
                    continue;
                }
                m_valueDrawers[index]->Draw(context);
                SR_IMMEDIATE_GUI_NS::EndGroup();
            }
            SR_IMMEDIATE_GUI_NS::PopID();
            index++;
        }

        if (!variableToRemove.empty()) {
            pGraph->GetVariables().erase(variableToRemove);
        }

        SR_IMMEDIATE_GUI_NS::Separator();

        SR_IMMEDIATE_GUI_NS::InputText("##NewVariable", &m_newVariableName);
        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::Button("Add Variable")) {
            if (!m_newVariableName.empty()) {
                pGraph->GetVariables().emplace(SR_UTILS_NS::StringAtom(m_newVariableName), SR_UTILS_NS::Reflection::Value());
                m_newVariableName.clear();
            }
        }

        if (m_openedFunction.empty() && pGraph == m_pGraph.Get() && pGraph->GetDomain() == SR_FLUX_NS::FluxGraphDomain::Logic) {
            DrawFunctionsInspector(*pGraph);
        }

        SR_IMMEDIATE_GUI_NS::Separator();
        SR_IMMEDIATE_GUI_NS::TextColored(SR_FLUX_HINT_COLOR, "Select a node to edit its properties.");
    }

    /// ================================================= Верхняя панель ================================================

    void FluxEditor::TopPanelSave() {
        if (!m_graphAsset) {
            return;
        }

        if (!m_graphAsset->SaveAsset()) {
            SR_ERROR("FluxEditor::TopPanelSave() : failed to save asset \"{}\"!", m_graphAsset->GetResourcePath());
        }
    }

    void FluxEditor::TopPanelOpen() {
        auto&& path = SR_UTILS_NS::FileDialog::Instance().OpenDialog(
            SR_UTILS_NS::ResourceManager::Instance().GetResPath(),
            { { "Flux", "flux" }, { "Animator", "animator" } }
        );

        if (path.empty()) {
            return;
        }

        Inspect(path);
    }

    void FluxEditor::Execute() {
        if (!m_pGraph) {
            return;
        }

        if (m_pGraph->GetDomain() != SR_FLUX_NS::FluxGraphDomain::Logic) {
            SR_WARN("FluxEditor::Execute() : only Logic domain graphs can be executed from the editor!");
            return;
        }

        auto&& program = m_pGraph->Compile();
        if (!program) {
            SR_ERROR("FluxEditor::Execute() : failed to compile graph!");
            return;
        }
        const SR_FLUX_NS::FluxProgram* pProgram = &program.value();

        SR_UTILS_NS::String programStr;
        pProgram->SaveToString(programStr);
        SR_LOG("FluxEditor::Execute() : compiled program:\n{}", programStr);

        if (pProgram->labels.empty()) {
            SR_WARN("FluxEditor::Execute() : graph has no events to execute!");
            return;
        }

        SR_HTYPES_NS::Ref<SR_FLUX_NS::FluxRuntime> pRuntime = new SR_FLUX_NS::FluxRuntime(pProgram);

        const SR_UTILS_NS::String& labelName = pProgram->labels.front().name;
        SR_LOG("FluxEditor::Execute() : running event \"{}\"...", labelName);

        if (!pRuntime->RunToCompletion(labelName, {})) {
            SR_ERROR("FluxEditor::Execute() : event \"{}\" failed!", labelName);
        }
    }
}

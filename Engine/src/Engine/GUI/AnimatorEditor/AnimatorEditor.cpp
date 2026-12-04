//
// Created by Monika on 14.01.2023.
//

#include <Engine/GUI/AnimatorEditor/AnimatorEditor.h>
#include <Engine/GUI/FluxEditor/FluxEditor.h>
#include <Engine/GUI/EditorGUI.h>
#include <Engine/GUI/PropertyDrawers/ObjectPropertyDrawer.h>
#include <Engine/GUI/PropertyDrawer.h>
#include <Engine/EngineCommands.h>

#include <Graphics/Animations/Animator.h>
#include <Graphics/Animations/AnimationPoseNodes.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>
#include <ImmediateGUI/GUI/NodeEditor.h>

#include <Utils/Resources/ResourceManager.h>
#include <Utils/FileSystem/FileDialog.h>
#include <Utils/TypeTraits/Factory.h>
#include <Utils/Events/Broadcaster.h>
#include <Utils/Common/SubscriptionMessage.h>
#include <Utils/Reflection/Value.h>

#include <Codegen/AnimatorEditor.generated.hpp>

namespace SR_CORE_GUI_NS {
    AnimatorEditor::AnimatorEditor()
        : Super("Animator")
    { }

    AnimatorEditor::~AnimatorEditor() {
        ResetActive();
    }

    void AnimatorEditor::Init() {
        Super::Init();

        if (!m_propertyDrawer) {
            m_propertyDrawer = SRNew<SR_CORE_GUI_NS::ObjectPropertyDrawer>();
        }

        m_onCommandRedoSubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_ON_COMMAND_REDO_ID, [this](const SR_UTILS_NS::SubscriptionMessage& msg) {
            m_skipInspect = true;
        });
        m_onCommandUndoSubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_ON_COMMAND_UNDO_ID, [this](const SR_UTILS_NS::SubscriptionMessage& msg) {
            m_skipInspect = true;
        });
        m_doInspectEntitySubscription = SR_UTILS_NS::Broadcaster::Instance().Subscribe(SR_UTILS_NS::Events::EVENT_DO_INSPECT_ENTITY_ID, [this](const SR_UTILS_NS::SubscriptionMessage& msg) {
            if (msg.GetStringAtom("ClassName") != SR_ANIMATIONS_NS::Animator::GetClassStaticName()) {
                return;
            }
            const auto entityId = msg.GetInt("EntityId");
            auto&& pEngine = dynamic_cast<EditorGUI*>(GetManager())->GetEngine();
            auto&& pEntity = pEngine->GetScene()->GetEntityController()->FindById(entityId);
            if (!pEntity) {
                SR_ERROR("AnimatorEditor::Init() : failed to find entity with id: {}", entityId);
                return;
            }
            if (auto&& pAnimator = pEntity.DynamicCast<SR_ANIMATIONS_NS::Animator>()) {
                InspectAnimator(pAnimator);
            }
        });
    }

    void AnimatorEditor::SetActiveAsset(const SR_ANIMATIONS_NS::AnimationGraphAsset::Ptr& pAsset) {
        if (m_pActiveAsset == pAsset) {
            return;
        }

        if (m_pActiveAsset) {
            m_pActiveAsset->RemoveUsePoint();
        }

        m_pActiveAsset = pAsset;

        if (m_pActiveAsset) {
            m_pActiveAsset->AddUsePoint();
        }
    }

    void AnimatorEditor::ResetActive() {
        SetActiveAsset(SR_ANIMATIONS_NS::AnimationGraphAsset::Ptr());
        m_pActiveGraph.Reset();
        m_animator.Reset();
        m_live = false;
        m_machineNodeId = SR_ID_INVALID;
        m_subMachinePath.clear();
        m_currentFile = SR_UTILS_NS::Path();
    }

    void AnimatorEditor::Inspect(const SR_UTILS_NS::Path& path) {
        ResetActive();

        if (path.IsEmpty()) {
            return;
        }

        m_currentFile = path;
        m_tab = Tab::Graph;

        Open();
        Focus();

        auto&& loadPath = path.RemoveSubPath(SR_UTILS_NS::ResourceManager::Instance().GetResPath());
        auto&& pAsset = SR_UTILS_NS::Asset::Load<SR_ANIMATIONS_NS::AnimationGraphAsset>(loadPath);
        if (!pAsset || !pAsset->GetGraph()) {
            SR_ERROR("AnimatorEditor::Inspect() : failed to load animation graph asset: {}", loadPath);
            return;
        }

        SetActiveAsset(pAsset);
        m_pActiveGraph = pAsset->GetGraph();
    }

    void AnimatorEditor::InspectAnimator(const SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator>& pAnimator) {
        ResetActive();

        if (!pAnimator) {
            return;
        }

        pAnimator->SyncSources();

        m_animator = pAnimator;
        m_live = true;
        m_pActiveGraph = pAnimator->GetGraph();
        m_currentFile = pAnimator->GetGraphPath();
        m_tab = Tab::Graph;

        auto&& slot = pAnimator->GetGraphSlot();
        if (slot.GetMode() == SR_UTILS_NS::AssetSlotMode::File) {
            SetActiveAsset(SR_UTILS_NS::DynamicPointerCast<SR_ANIMATIONS_NS::AnimationGraphAsset>(slot.GetAsset()));
        }

        Open();
        Focus();
    }

    void AnimatorEditor::OpenStateMachine(const SR_FLUX_NS::FluxGraph* pPoseGraph, const uint32_t nodeId) {
        if (!m_pActiveGraph || m_pActiveGraph->GetPoseGraph() != pPoseGraph) {
            SR_WARN("AnimatorEditor::OpenStateMachine() : the graph is not opened in the animator editor!");
            return;
        }

        SelectMachine(nodeId);
        Open();
        Focus();
    }

    void AnimatorEditor::SelectMachine(const uint32_t nodeId) {
        m_machineNodeId = nodeId;
        m_subMachinePath.clear();
        m_tab = Tab::StateMachine;
        m_skipSync = true;
        m_nodeGraphEditor->ClearSelection();
        m_nodeGraphEditor->ResetEditor();
    }

    void AnimatorEditor::OpenPoseGraph() {
        auto&& pFluxEditor = GetManager()->GetWidget<FluxEditor>();
        if (!pFluxEditor || !m_pActiveGraph) {
            return;
        }

        pFluxEditor->InspectEmbedded(m_pActiveGraph->GetPoseGraph(), m_pActiveAsset);
    }

    SR_ANIMATIONS_NS::AnimationStateMachineNode* AnimatorEditor::GetMachineNode() const {
        auto&& pPoseGraph = m_pActiveGraph ? m_pActiveGraph->GetPoseGraph() : nullptr;
        auto&& pNode = pPoseGraph ? pPoseGraph->GetNode(m_machineNodeId) : nullptr;
        if (!pNode) {
            return nullptr;
        }
        return dynamic_cast<SR_ANIMATIONS_NS::AnimationStateMachineNode*>(const_cast<SR_FLUX_NS::FluxNativeNode*>(pNode->GetNative().Get()));
    }

    void AnimatorEditor::DrawNodeEditor() {
        const float_t lineHeight = SR_IMMEDIATE_GUI_NS::GetFrameHeightWithSpacing();

        const bool isGraph = m_tab == Tab::Graph;
        const bool isStateMachine = m_tab == Tab::StateMachine;

        if (SR_IMMEDIATE_GUI_NS::ButtonColoredText("Graph", isGraph ? SR_MATH_NS::FColor(0.25f, 0.7f, 1.0f, 1.0f) : SR_MATH_NS::FColor(0.35f, 0.35f, 0.35f, 1.0f), SR_MATH_NS::FVector2(lineHeight * 4.f, 0.f))) {
            m_tab = Tab::Graph;
            m_subMachinePath.clear();
            m_nodeGraphEditor->ClearSelection();
            m_nodeGraphEditor->ResetEditor();
        }
        SR_IMMEDIATE_GUI_NS::SameLine();
        if (SR_IMMEDIATE_GUI_NS::ButtonColoredText("State Machine", isStateMachine ? SR_MATH_NS::FColor(0.25f, 0.7f, 1.0f, 1.0f) : SR_MATH_NS::FColor(0.35f, 0.35f, 0.35f, 1.0f), SR_MATH_NS::FVector2(lineHeight * 7.f, 0.f))) {
            m_tab = Tab::StateMachine;
            m_nodeGraphEditor->ClearSelection();
            m_nodeGraphEditor->ResetEditor();
        }

        /// источник графа у Animator могли сменить в инспекторе
        if (m_live && m_animator && m_animator->GetGraph() != m_pActiveGraph.Get()) {
            InspectAnimator(m_animator);
        }

        if (m_pActiveGraph && m_live) {
            SR_IMMEDIATE_GUI_NS::SameLine();
            if (SR_IMMEDIATE_GUI_NS::ButtonColoredText("Disable live mode", SR_MATH_NS::FColor(1.0f, 0.25f, 0.25f, 1.0f), SR_MATH_NS::FVector2(lineHeight * 7.f, 0.f))) {
                /// встроенный граф вне Animator не открыть
                Inspect(m_currentFile);
            }
        }

        if (IsStateMachineActive()) {
            DrawMachineBreadcrumbs();
        }

        SR_IMMEDIATE_GUI_NS::Separator();

        if (!m_nodeGraphEditor) {
            return;
        }

        if (m_tab == Tab::Graph) {
            DrawGraphTab();
            return;
        }

        const auto size = SR_IMMEDIATE_GUI_NS::GetContentRegionAvail();
        if (SR_IMMEDIATE_GUI_NS::BeginChild("Node Editor")) {
            m_backgroundText.clear();
            if (m_pActiveAsset) {
                m_backgroundText = "Animator: ";
                m_backgroundText += m_pActiveAsset->GetResourcePath().View();
            }
            else if (m_pActiveGraph && m_live && m_animator) {
                m_backgroundText = "Animator: embedded in ";
                m_backgroundText += m_animator->GetGameObject()->GetName();
            }
            if (!IsStateMachineActive()) {
                m_nodeGraphEditor->ClearSelection();
                SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(1.0f, 0.25f, 0.25f, 1.0f), "State machine is not selected! Select it on the Graph tab.");
            }
            else {
                SyncLogicToVisual();
                m_nodeGraphEditor->SetStyleType(SR_IMMEDIATE_GUI_NS::NodeEditorStyleType::StateMachine);
                m_nodeGraphEditor->SetBackgroundText(m_backgroundText);
                m_nodeGraphEditor->SetSize(size);
                m_nodeGraphEditor->Draw();
                SyncVisualToLogic();
            }
            SR_IMMEDIATE_GUI_NS::EndChild();
        }

        if (m_serializer && !SR_UTILS_NS::Input::Instance().GetKey(SR_UTILS_NS::KeyCode::MouseLeft)) {
            auto&& pEngine = dynamic_cast<EditorGUI*>(GetManager())->GetEngine();
            auto&& cmd = new SR_CORE_NS::Commands::SerializableChange(pEngine, m_pActiveGraph.DynamicCast<SR_UTILS_NS::SRClass>(), std::move(m_serializer));
            pEngine->GetCmdManager()->Store(cmd);
        }
    }

    void AnimatorEditor::DrawGraphTab() {
        if (!m_pActiveGraph) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(0.7f, 0.7f, 0.7f, 1.0f), "Open an animator asset or inspect an Animator.");
            return;
        }

        if (SR_IMMEDIATE_GUI_NS::Button("Edit pose graph")) {
            OpenPoseGraph();
        }

        SR_IMMEDIATE_GUI_NS::Separator();
        SR_IMMEDIATE_GUI_NS::Text("State machines");

        auto&& pPoseGraph = m_pActiveGraph->GetPoseGraph();
        uint32_t count = 0;
        for (auto&& node : pPoseGraph->GetNodes()) {
            if (!dynamic_cast<const SR_ANIMATIONS_NS::AnimationStateMachineNode*>(node.GetNative().Get())) {
                continue;
            }

            ++count;
            SR_IMMEDIATE_GUI_NS::PushID(static_cast<int32_t>(node.GetId()));
            if (SR_IMMEDIATE_GUI_NS::Button(SR_FORMAT("State Machine #{}", node.GetId()).c_str())) {
                SelectMachine(node.GetId());
            }
            SR_IMMEDIATE_GUI_NS::PopID();
        }

        if (count == 0) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(0.7f, 0.7f, 0.7f, 1.0f), "The pose graph has no State Machine nodes.");
        }
    }

    void AnimatorEditor::DrawMachineBreadcrumbs() {
        auto&& pNode = GetMachineNode();
        if (!pNode || !pNode->GetMachine()) {
            return;
        }

        const float_t lineHeight = SR_IMMEDIATE_GUI_NS::GetFrameHeightWithSpacing();
        const SR_MATH_NS::FColor activeColor(0.25f, 0.7f, 1.0f, 1.0f);
        const SR_MATH_NS::FColor parentColor(0.35f, 0.35f, 0.35f, 1.0f);

        /// глубина, до которой надо подняться по клику; SR_ID_INVALID - не кликали
        uint32_t depth = SR_ID_INVALID;

        if (SR_IMMEDIATE_GUI_NS::ButtonColoredText("Root", m_subMachinePath.empty() ? activeColor : parentColor, SR_MATH_NS::FVector2(lineHeight * 4.f, 0.f))) {
            depth = 0;
        }

        const SR_ANIMATIONS_NS::AnimationStateMachine* pMachine = pNode->GetMachine().Get();
        for (uint32_t i = 0; i < m_subMachinePath.size(); ++i) {
            auto&& pSubState = dynamic_cast<SR_ANIMATIONS_NS::AnimationSubStateMachineState*>(pMachine->GetStateOrNull(m_subMachinePath[i]));
            if (!pSubState || !pSubState->GetSubMachine()) {
                break;
            }

            SR_IMMEDIATE_GUI_NS::SameLine();
            SR_IMMEDIATE_GUI_NS::Text(">");
            SR_IMMEDIATE_GUI_NS::SameLine();

            SR_IMMEDIATE_GUI_NS::PushID(static_cast<int32_t>(i));
            const bool isLast = i + 1 == m_subMachinePath.size();
            if (SR_IMMEDIATE_GUI_NS::ButtonColoredText(pSubState->GetStateName().c_str(), isLast ? activeColor : parentColor, SR_MATH_NS::FVector2(0.f, 0.f))) {
                depth = i + 1;
            }
            SR_IMMEDIATE_GUI_NS::PopID();

            pMachine = pSubState->GetSubMachine().Get();
        }

        if (depth != SR_ID_INVALID && depth < m_subMachinePath.size()) {
            m_subMachinePath.resize(depth);
            m_skipSync = true;
            m_nodeGraphEditor->ClearSelection();
            m_nodeGraphEditor->ResetEditor();
        }
    }

    SR_ANIMATIONS_NS::AnimationStateMachine* AnimatorEditor::GetActiveMachine() {
        auto&& pNode = GetMachineNode();
        if (!pNode || !pNode->GetMachine()) {
            return nullptr;
        }

        const SR_ANIMATIONS_NS::AnimationStateMachine* pMachine = pNode->GetMachine().Get();
        for (uint32_t i = 0; i < m_subMachinePath.size(); ++i) {
            auto&& pSubState = dynamic_cast<SR_ANIMATIONS_NS::AnimationSubStateMachineState*>(pMachine->GetStateOrNull(m_subMachinePath[i]));
            if (!pSubState || !pSubState->GetSubMachine()) {
                m_subMachinePath.resize(i);
                break;
            }
            pMachine = pSubState->GetSubMachine().Get();
        }

        /// редактор правит определение графа на месте
        return const_cast<SR_ANIMATIONS_NS::AnimationStateMachine*>(pMachine);
    }

    void AnimatorEditor::OnNodeTypeSelected(SR_UTILS_NS::StringAtom type, SR_MATH_NS::FVector2 pos) {
        if (!IsStateMachineActive()) {
            return;
        }

        auto&& pMachine = GetActiveMachine();
        auto&& pState = SR_UTILS_NS::Factory::Instance().Create<SR_ANIMATIONS_NS::AnimationState>(type);
        if (pMachine && pState) {
            pMachine->AddState(pState.Get());
            pState->SetEditorPosition(SR_IMMEDIATE_GUI_NS::NodeEditor::ScreenToCanvas(pos));
        }
    }

    void AnimatorEditor::SyncLogicToVisual() {
        SR_TRACY_ZONE;

        m_nodeGraphEditor->ResetEditor();

        auto&& pMachine = GetActiveMachine();
        if (!pMachine) {
            return;
        }

        m_nodeGraphEditor->SetNodePopupCallback([this](SR_IMMEDIATE_GUI_NS::NodeInstance& node, const SR_MATH_NS::FVector2& pos) {
            auto&& pActiveMachine = GetActiveMachine();
            auto&& pRuntime = GetActiveMachineRuntime();
            if (pActiveMachine && pRuntime && SR_IMMEDIATE_GUI_NS::MenuItem("Fast forward")) {
                if (auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(node.GetUserData())) {
                    pActiveMachine->FastForwardState(pState->GetStateIndex(), *pRuntime);
                }
            }
            if (SR_IMMEDIATE_GUI_NS::MenuItem("New transition")) {
                m_nodeGraphEditor->CreateStateMachineTransition(node);
            }
        });

        m_nodeGraphEditor->SetSomethingChangedCallback([this]() {
            if (!m_serializer) {
                m_serializer = SR_CORE_NS::Commands::CreateSerializer();
                SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pActiveGraph, SR_UTILS_NS::COMMAND_DATA_ID);
            }
        });

        m_nodeGraphEditor->SetNodeDoubleClickedCallback([this](SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
            auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(node.GetUserData());
            if (auto&& pSubState = dynamic_cast<SR_ANIMATIONS_NS::AnimationSubStateMachineState*>(pState)) {
                m_subMachinePath.emplace_back(pSubState->GetStateIndex());
                m_skipSync = true;
                m_nodeGraphEditor->ResetEditor();
                m_nodeGraphEditor->ClearSelection();
            }
        });

        m_nodeGraphEditor->SetNodeDeletedCallback([](SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
            auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(node.GetUserData());
            if (pState && pState->GetMachine()) {
                pState->GetMachine()->RemoveState(pState);
            }
        });

        m_nodeGraphEditor->SetLinkDeletedCallback([](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            if (auto&& pTransition = static_cast<SR_ANIMATIONS_NS::AnimationStateTransition*>(link.GetUserData())) {
                if (auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(link.GetOutputPin()->GetNode()->GetUserData())) {
                    pState->RemoveTransition(pTransition);
                }
            }
        });

        m_nodeGraphEditor->SetLinkCreatedCallback([](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            auto&& pSourceState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(link.GetOutputPin()->GetNode()->GetUserData());
            auto&& pTargetState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(link.GetInputPin()->GetNode()->GetUserData());
            pSourceState->GetMachine()->AddTransition(pSourceState, pTargetState);
        });

        m_nodeGraphEditor->SetBackgroundPopupCallback([this](const SR_MATH_NS::FVector2& pos) {
            BuildNodeMenu(m_categories, SR_ANIMATIONS_NS::AnimationState::GetClassStaticName());
            SR_IMMEDIATE_GUI_NS::InputText("##NodeSearch", &m_createNodeSearch);
            SR_IMMEDIATE_GUI_NS::Separator();
            DrawNodeMenuRecursive(m_categories, "", pos);
        });

        auto&& pRuntime = GetActiveMachineRuntime();

        pMachine->ForEachState([this, pRuntime](SR_ANIMATIONS_NS::AnimationState& state) {
            if (auto&& pNode = m_nodeGraphEditor->CreateNode()) {
                const uint32_t stateIndex = state.GetStateIndex();
                const bool hasRuntime = pRuntime && stateIndex < pRuntime->states.size();
                const bool isActive = hasRuntime && (pRuntime->currentState == stateIndex || pRuntime->transitionDestination == stateIndex);

                state.SetUserData(pNode);
                pNode->SetUserData(&state);
                pNode->SetPosition(state.GetEditorPosition());
                pNode->SetTitle(state.GetStateName());
                pNode->SetProgress(isActive ? pRuntime->states[stateIndex]->GetProgress() : 0.f);

                /// в Entry и Any State переходы не ведут, из Exit не выходят
                const bool hasInput = !dynamic_cast<SR_ANIMATIONS_NS::AnimationEntryPointState*>(&state) && !dynamic_cast<SR_ANIMATIONS_NS::AnimationAnyState*>(&state);
                const bool hasOutput = !dynamic_cast<SR_ANIMATIONS_NS::AnimationExitState*>(&state);
                if (hasInput) {
                    pNode->AddInputPin("In", SR_IMMEDIATE_GUI_NS::PinTypeInfo(nullptr, true));
                }
                if (hasOutput) {
                    pNode->AddOutputPin("Out", SR_IMMEDIATE_GUI_NS::PinTypeInfo(nullptr, true));
                }
            }
        });

        pMachine->ForEachState([pMachine, pRuntime](SR_ANIMATIONS_NS::AnimationState& state) {
            auto&& pNode = state.GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>();
            if (!pNode) {
                return;
            }

            const uint32_t stateIndex = state.GetStateIndex();
            auto&& transitions = state.GetTransitions();

            for (uint32_t transitionIndex = 0; transitionIndex < transitions.size(); ++transitionIndex) {
                auto&& pTransition = transitions[transitionIndex];
                auto&& pTargetState = pTransition ? pMachine->GetStateOrNull(static_cast<uint32_t>(pTransition->GetTargetIndex())) : nullptr;
                if (!pTargetState) {
                    continue;
                }

                auto&& pTargetNodeInstance = pTargetState->GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>();
                if (!pTargetNodeInstance) {
                    continue;
                }

                const bool hasRuntime = pRuntime && stateIndex < pRuntime->transitions.size() && transitionIndex < pRuntime->transitions[stateIndex].size();

                auto&& pLink = pNode->LinkTo(pTargetNodeInstance, 0, 0);
                pLink->SetProgress(hasRuntime ? pTransition->GetProgress(pRuntime->transitions[stateIndex][transitionIndex]) : 0.f);
                pLink->SetActive(hasRuntime && pRuntime->transitions[stateIndex][transitionIndex].isActive);
                pLink->SetUserData(pTransition.Get());
            }
        });
    }

    void AnimatorEditor::SyncVisualToLogic() {
        SR_TRACY_ZONE;

        if (m_skipSync) {
            m_skipSync = false;
            return;
        }

        if (auto&& pMachine = GetActiveMachine()) {
            pMachine->ForEachState([](SR_ANIMATIONS_NS::AnimationState& state) {
                if (auto&& pNode = state.GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>()) {
                    state.SetEditorPosition(pNode->GetPosition());
                }
            });
        }
    }

    void AnimatorEditor::DrawInspectPanel() {
        if (!m_pActiveGraph) {
            return;
        }

        if (m_skipInspect) {
            m_skipInspect = false;
            return;
        }

        if (!m_propertyDrawer) {
            m_propertyDrawer = SRNew<SR_CORE_GUI_NS::ObjectPropertyDrawer>();
        }

        SR_IMMEDIATE_GUI_NS::Text("Properties");
        SR_IMMEDIATE_GUI_NS::Separator();

        SR_UTILS_NS::SRClass* pSelectedObject = nullptr;

        if (IsStateMachineActive()) {
            auto&& selectedNodes = m_nodeGraphEditor->GetSelectedNodes();
            auto&& selectedLinks = m_nodeGraphEditor->GetSelectedLinks();
            if (selectedNodes.size() == 1) {
                pSelectedObject = static_cast<SR_ANIMATIONS_NS::AnimationState*>(selectedNodes.front()->GetUserData());
            }
            else if (selectedLinks.size() == 1) {
                auto&& pUserData = selectedLinks.front()->GetUserData();
                pSelectedObject = pUserData ? static_cast<SR_ANIMATIONS_NS::AnimationStateTransition*>(pUserData) : nullptr;
            }
        }
        else if (m_tab == Tab::Graph) {
            pSelectedObject = m_pActiveGraph.Get();
        }

        if (!pSelectedObject) {
            SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(0.7f, 0.7f, 0.7f, 1.0f), "Select a state node to edit its properties (including transitions/conditions).");
            return;
        }

        SR_UTILS_NS::Reflection::Value value = SR_UTILS_NS::Reflection::Value::CreateRef(*pSelectedObject);

        PropertyDrawerContext context(&value);
        context.pEditor = dynamic_cast<EditorGUI*>(GetManager());

        const float_t lineHeight = SR_IMMEDIATE_GUI_NS::GetFontSize() + SR_IMMEDIATE_GUI_NS::GetFramePadding().y * 2.0f;
        float_t windowWidth = SR_IMMEDIATE_GUI_NS::GetWindowSize().x;
        context.lineHeight = lineHeight;
        context.fieldHeight = lineHeight;
        context.axisButtonWidth = context.lineHeight;
        context.spaceWidth = windowWidth;
        context.fieldTitleWidth = windowWidth * 0.33f;
        context.fieldWidth = windowWidth * 0.67f;
        context.noHeader = true;
        context.openedByDefault = true;
        context.pOwner = pSelectedObject;
        context.pUID = pSelectedObject;
        context.onBeforeChangeCallback = [this](bool drag) {
            if (!m_serializer) {
                m_serializer = SR_CORE_NS::Commands::CreateSerializer();
                SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pActiveGraph, SR_UTILS_NS::COMMAND_DATA_ID);
            }
        };
        m_propertyDrawer->Draw(context);
    }

    void AnimatorEditor::TopPanelSave() {
        if (!m_pActiveGraph) {
            return;
        }

        if (!m_pActiveAsset) {
            SR_LOG("AnimatorEditor::TopPanelSave() : the graph is embedded, it is saved with the scene or prefab");
            return;
        }

        if (!m_pActiveAsset->SaveAsset()) {
            SR_ERROR("AnimatorEditor::TopPanelSave() : failed to save asset \"{}\"!", m_pActiveAsset->GetResourcePath());
        }
    }

    SR_ANIMATIONS_NS::AnimationStateMachineRuntime* AnimatorEditor::GetActiveMachineRuntime() {
        auto&& pNode = GetMachineNode();
        auto&& pInstance = m_live && m_animator ? m_animator->GetGraphInstance() : nullptr;
        if (!pNode || !pInstance) {
            return nullptr;
        }

        auto&& pRuntime = pInstance->FindStateMachineRuntime(pNode->GetMachine().Get());
        for (const uint32_t stateIndex : m_subMachinePath) {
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

    void AnimatorEditor::TopPanelOpen() {
        auto&& path = SR_UTILS_NS::FileDialog::Instance().OpenDialog(
            SR_UTILS_NS::ResourceManager::Instance().GetResPath(),
            { { "Animator", "animator" } }
        );

        if (path.empty()) {
            return;
        }

        Inspect(path);
    }
}

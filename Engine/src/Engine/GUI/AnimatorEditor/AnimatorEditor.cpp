//
// Created by Monika on 14.01.2023.
//

#include <Engine/GUI/AnimatorEditor/AnimatorEditor.h>
#include <Engine/GUI/EditorGUI.h>
#include <Engine/GUI/PropertyDrawers/ObjectPropertyDrawer.h>
#include <Engine/GUI/PropertyDrawer.h>
#include <Engine/EngineCommands.h>

#include <Graphics/Animations/Animator.h>
#include <Graphics/Animations/AnimationGraphNode.h>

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
        m_pActiveGraph = new SR_ANIMATIONS_NS::AnimationGraph();
        pAsset->GetGraph()->CloneTo(*m_pActiveGraph);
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
            if (!IsStateMachineActive() && m_tab == Tab::StateMachine) {
                m_nodeGraphEditor->ClearSelection();
                SR_IMMEDIATE_GUI_NS::TextColored(SR_MATH_NS::FColor(1.0f, 0.25f, 0.25f, 1.0f), "State machine is not active!");
            }
            else {
                SyncLogicToVisual();
                m_nodeGraphEditor->SetStyleType(m_tab == Tab::Graph ?
                    SR_IMMEDIATE_GUI_NS::NodeEditorStyleType::Graph :
                    SR_IMMEDIATE_GUI_NS::NodeEditorStyleType::StateMachine
                );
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

    void AnimatorEditor::DrawMachineBreadcrumbs() {
        auto&& pNode = m_pActiveStateMachine.Lock();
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
        auto&& pNode = m_pActiveStateMachine.Lock();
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
        if (IsStateMachineActive()) {
            auto&& pMachine = GetActiveMachine();
            auto&& pState = SR_UTILS_NS::Factory::Instance().Create<SR_ANIMATIONS_NS::AnimationState>(type);
            if (pMachine && pState) {
                pMachine->AddState(pState.Get());
                pState->SetEditorPosition(SR_IMMEDIATE_GUI_NS::NodeEditor::ScreenToCanvas(pos));
            }
        }
        else {
            if (auto&& pNode = SR_UTILS_NS::Factory::Instance().Create<SR_ANIMATIONS_NS::AnimationGraphNode>(type)) {
                auto&& pGraphNode = m_pActiveGraph->AddNode(pNode.Get());
                pGraphNode->SetEditorPosition(SR_IMMEDIATE_GUI_NS::NodeEditor::ScreenToCanvas(pos));
            }
        }
    }

    void AnimatorEditor::SyncLogicToVisual() {
        SR_TRACY_ZONE;

        m_nodeGraphEditor->ResetEditor();

        if (!m_pActiveGraph) {
            return;
        }

        m_nodeGraphEditor->SetNodePopupCallback([this](SR_IMMEDIATE_GUI_NS::NodeInstance& node, const SR_MATH_NS::FVector2& pos) {
            if (IsStateMachineActive()) {
                auto&& pMachine = GetActiveMachine();
                auto&& pRuntime = GetActiveMachineRuntime();
                if (pMachine && pRuntime && SR_IMMEDIATE_GUI_NS::MenuItem("Fast forward")) {
                    if (auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(node.GetUserData())) {
                        pMachine->FastForwardState(pState->GetStateIndex(), *pRuntime);
                    }
                }
                if (SR_IMMEDIATE_GUI_NS::MenuItem("New transition")) {
                    m_nodeGraphEditor->CreateStateMachineTransition(node);
                }
            }
        });

        m_nodeGraphEditor->SetSomethingChangedCallback([this]() {
            if (!m_serializer) {
                m_serializer = SR_CORE_NS::Commands::CreateSerializer();
                SR_UTILS_NS::Serialization::Save(*m_serializer, *m_pActiveGraph, SR_UTILS_NS::COMMAND_DATA_ID);
            }
        });

        m_nodeGraphEditor->SetNodeDoubleClickedCallback([this](SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
            if (!IsStateMachineActive()) {
                auto&& pGraphNode = static_cast<SR_ANIMATIONS_NS::AnimationGraphNode*>(node.GetUserData());
                if (auto&& pSMNode = dynamic_cast<SR_ANIMATIONS_NS::AnimationGraphNodeStateMachine*>(pGraphNode)) {
                    m_tab = Tab::StateMachine;
                    m_skipSync = true;
                    m_pActiveStateMachine = pSMNode;
                    m_subMachinePath.clear();
                    m_nodeGraphEditor->ResetEditor();
                    m_nodeGraphEditor->ClearSelection();
                }
                return;
            }

            auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(node.GetUserData());
            if (auto&& pSubState = dynamic_cast<SR_ANIMATIONS_NS::AnimationSubStateMachineState*>(pState)) {
                m_subMachinePath.emplace_back(pSubState->GetStateIndex());
                m_skipSync = true;
                m_nodeGraphEditor->ResetEditor();
                m_nodeGraphEditor->ClearSelection();
            }
        });

        m_nodeGraphEditor->SetNodeDeletedCallback([this](SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
            if (IsStateMachineActive()) {
                auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(node.GetUserData());
                if (pState && pState->GetMachine()) {
                    pState->GetMachine()->RemoveState(pState);
                }
            }
            else {
                if (auto&& pNodeData = (SR_ANIMATIONS_NS::AnimationGraphNode*)node.GetUserData()) {
                    m_pActiveGraph->RemoveNode(pNodeData->GetIndex());
                }
            }
        });

        m_nodeGraphEditor->SetLinkDeletedCallback([this](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            if (IsStateMachineActive()) {
                if (auto&& pTransition = static_cast<SR_ANIMATIONS_NS::AnimationStateTransition*>(link.GetUserData())) {
                    if (auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(link.GetOutputPin()->GetNode()->GetUserData())) {
                        pState->RemoveTransition(pTransition);
                    }
                }
            }
            else {
                auto&& pInputPin = link.GetInputPin();
                auto&& pInputNode = pInputPin->GetNode();
                const uint32_t inputIndex = pInputNode->GetPinIndex(pInputPin);
                static_cast<SR_ANIMATIONS_NS::AnimationGraphNode*>(pInputNode->GetUserData())->BreakLink(inputIndex);
            }
        });

        m_nodeGraphEditor->SetLinkCreatedCallback([this](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            auto&& pInputPin = link.GetInputPin();
            auto&& pOutputPin = link.GetOutputPin();
            auto&& pInputNode = pInputPin->GetNode();
            auto&& pOutputNode = pOutputPin->GetNode();
            if (m_tab == Tab::StateMachine) {
                auto&& pSourceState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(pOutputNode->GetUserData());
                auto&& pTargetState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(pInputNode->GetUserData());
                pSourceState->GetMachine()->AddTransition(pSourceState, pTargetState);
            }
            else {
                const uint32_t inputIndex = pInputNode->GetPinIndex(pInputPin);
                const uint32_t outputIndex = pOutputNode->GetPinIndex(pOutputPin);
                static_cast<SR_ANIMATIONS_NS::AnimationGraphNode*>(pOutputNode->GetUserData())->ConnectTo(
                    static_cast<SR_ANIMATIONS_NS::AnimationGraphNode*>(pInputNode->GetUserData()), outputIndex, inputIndex
                );
            }
        });

        m_nodeGraphEditor->SetBackgroundPopupCallback([this](const SR_MATH_NS::FVector2& pos) {
            if (m_pActiveGraph) {
                if (m_nodeSearchTabCached != m_tab) {
                    m_nodeSearchTabCached = m_tab;
                    m_createNodeSearch.clear();
                    m_availableNodeTypes.clear();
                }

                BuildNodeMenu(m_categories, m_tab == Tab::Graph ?
                    SR_ANIMATIONS_NS::AnimationGraphNode::GetClassStaticName() :
                    SR_ANIMATIONS_NS::AnimationState::GetClassStaticName()
                );
                SR_IMMEDIATE_GUI_NS::InputText("##NodeSearch", &m_createNodeSearch);
                SR_IMMEDIATE_GUI_NS::Separator();
                DrawNodeMenuRecursive(m_categories, "", pos);
            }
        });

        if (IsStateMachineActive()) {
            auto&& pMachine = GetActiveMachine();
            auto&& pRuntime = GetActiveMachineRuntime();
            if (!pMachine) {
                return;
            }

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
        else {
            m_pActiveGraph->ForEachNode([this](SR_ANIMATIONS_NS::AnimationGraphNode& node) {
                if (auto&& pNode = m_nodeGraphEditor->CreateNode()) {
                    node.SetUserData(pNode);
                    pNode->SetUserData(&node);
                    pNode->SetPosition(node.GetEditorPosition());
                    pNode->SetTitle(node.GetMeta()->GetDisplayName());
                    for (auto&& inputLink : node.GetInputLinks()) {
                        pNode->AddInputPin(inputLink.name, SR_IMMEDIATE_GUI_NS::PinTypeInfo(nullptr, true));
                    }
                    for (auto&& outputLink : node.GetOutputLinks()) {
                        pNode->AddOutputPin(outputLink.name, SR_IMMEDIATE_GUI_NS::PinTypeInfo(nullptr, true));
                    }
                }
            });

            m_pActiveGraph->ForEachNode([this](SR_ANIMATIONS_NS::AnimationGraphNode& node) {
                if (auto&& pNode = node.GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>()) {
                    uint32_t inputIndex = 0;
                    for (auto&& inputLink : node.GetInputLinks()) {
                        inputIndex++;
                        if (inputLink.IsConnected()) {
                            auto&& pTargetNode = m_pActiveGraph->GetNode(inputLink.GetTargetNodeIndex());
                            if (auto&& pTargetNodeInstance = pTargetNode->GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>()) {
                                pTargetNodeInstance->LinkTo(pNode, inputLink.GetTargetPinIndex(), inputIndex - 1);
                            }
                        }
                    }
                }
            });
        }
    }

    void AnimatorEditor::SyncVisualToLogic() {
        SR_TRACY_ZONE;

        if (m_skipSync) {
            m_skipSync = false;
            return;
        }

        if (!m_pActiveGraph) {
            return;
        }

        if (IsStateMachineActive()) {
            if (auto&& pMachine = GetActiveMachine()) {
                pMachine->ForEachState([](SR_ANIMATIONS_NS::AnimationState& state) {
                    if (auto&& pNode = state.GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>()) {
                        state.SetEditorPosition(pNode->GetPosition());
                    }
                });
            }
        }
        else {
            m_pActiveGraph->ForEachNode([](SR_ANIMATIONS_NS::AnimationGraphNode& node) {
                if (auto&& pNode = node.GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>()) {
                    node.SetEditorPosition(pNode->GetPosition());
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

        auto&& selectedNodes = m_nodeGraphEditor->GetSelectedNodes();
        auto&& selectedLinks = m_nodeGraphEditor->GetSelectedLinks();
        if (selectedNodes.size() == 1) {
            if (IsStateMachineActive()) {
                pSelectedObject = static_cast<SR_ANIMATIONS_NS::AnimationState*>(selectedNodes.front()->GetUserData());
            }
            else {
                pSelectedObject = static_cast<SR_ANIMATIONS_NS::AnimationGraphNode*>(selectedNodes.front()->GetUserData());
            }
        }
        else if (selectedLinks.size() == 1) {
            if (IsStateMachineActive()) {
                auto&& pUserData = selectedLinks.front()->GetUserData();
                pSelectedObject = pUserData ? static_cast<SR_ANIMATIONS_NS::AnimationStateTransition*>(pUserData) : nullptr;
            }
        }

        if (!pSelectedObject && m_tab == Tab::Graph) {
            /// без выделения редактируются свойства самого графа - объявленные параметры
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

        auto&& pAssetGraph = m_pActiveAsset->GetGraph();
        if (!pAssetGraph) {
            SR_ERROR("AnimatorEditor::TopPanelSave() : asset \"{}\" has no graph!", m_pActiveAsset->GetResourcePath());
            return;
        }

        if (pAssetGraph != m_pActiveGraph.Get()) {
            m_pActiveGraph->CloneTo(*pAssetGraph);
        }

        if (!m_pActiveAsset->SaveAsset()) {
            SR_ERROR("AnimatorEditor::TopPanelSave() : failed to save asset \"{}\"!", m_pActiveAsset->GetResourcePath());
        }
    }

    SR_ANIMATIONS_NS::AnimationStateMachineRuntime* AnimatorEditor::GetActiveMachineRuntime() {
        auto&& pNode = m_pActiveStateMachine.Lock();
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


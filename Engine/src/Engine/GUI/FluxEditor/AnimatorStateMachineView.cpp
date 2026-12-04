//
// Created by Monika on 04.12.2026.
//

#include <Engine/GUI/FluxEditor/AnimatorStateMachineView.h>

#include <Graphics/Animations/AnimationStateMachine.h>
#include <Graphics/Animations/AnimationSubGraph.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

#include <Utils/Common/StringUtils.h>
#include <Utils/TypeTraits/Factory.h>
#include <Utils/TypeTraits/SRClassMeta.h>

namespace SR_CORE_GUI_NS {
    void AnimatorStateMachineView::SyncLogicToVisual(SR_IMMEDIATE_GUI_NS::NodeEditorInstance& editor, SR_ANIMATIONS_NS::AnimationStateMachine& machine,
        SR_ANIMATIONS_NS::AnimationStateMachineRuntime* pRuntime, const ChangeCallback& onBeforeChange
    ) {
        SR_TRACY_ZONE;

        m_onBeforeChange = onBeforeChange;

        editor.ResetEditor();

        auto&& pMachine = &machine;
        auto&& pEditor = &editor;

        editor.SetNodePopupCallback([this, pMachine, pRuntime, pEditor](SR_IMMEDIATE_GUI_NS::NodeInstance& node, const SR_MATH_NS::FVector2&) {
            auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(node.GetUserData());
            if (pRuntime && pState && SR_IMMEDIATE_GUI_NS::MenuItem("Fast forward")) {
                pMachine->FastForwardState(pState->GetStateIndex(), *pRuntime);
            }
            if (SR_IMMEDIATE_GUI_NS::MenuItem("New transition")) {
                pEditor->CreateStateMachineTransition(node);
            }
        });

        editor.SetSomethingChangedCallback([this]() {
            m_onBeforeChange();
        });

        editor.SetNodeDoubleClickedCallback([this](SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
            auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(node.GetUserData());
            if (dynamic_cast<SR_ANIMATIONS_NS::AnimationSubStateMachineState*>(pState) || dynamic_cast<SR_ANIMATIONS_NS::AnimationGraphState*>(pState)) {
                m_openedState = pState->GetStateIndex();
            }
        });

        editor.SetNodeDeletedCallback([](SR_IMMEDIATE_GUI_NS::NodeInstance& node) {
            auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(node.GetUserData());
            if (pState && pState->GetMachine()) {
                pState->GetMachine()->RemoveState(pState);
            }
        });

        editor.SetLinkDeletedCallback([](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            auto&& pTransition = static_cast<SR_ANIMATIONS_NS::AnimationStateTransition*>(link.GetUserData());
            auto&& pState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(link.GetOutputPin()->GetNode()->GetUserData());
            if (pTransition && pState) {
                pState->RemoveTransition(pTransition);
            }
        });

        editor.SetLinkCreatedCallback([](SR_IMMEDIATE_GUI_NS::LinkInstance& link) {
            auto&& pSourceState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(link.GetOutputPin()->GetNode()->GetUserData());
            auto&& pTargetState = static_cast<SR_ANIMATIONS_NS::AnimationState*>(link.GetInputPin()->GetNode()->GetUserData());
            if (pSourceState && pTargetState && pSourceState->GetMachine()) {
                pSourceState->GetMachine()->AddTransition(pSourceState, pTargetState);
            }
        });

        editor.SetBackgroundPopupCallback([this, pMachine](const SR_MATH_NS::FVector2& pos) {
            DrawCreateStateMenu(*pMachine, pos);
        });

        machine.ForEachState([&editor, pRuntime](SR_ANIMATIONS_NS::AnimationState& state) {
            auto&& pNode = editor.CreateNode();
            if (!pNode) {
                return;
            }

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
        });

        machine.ForEachState([pMachine, pRuntime](SR_ANIMATIONS_NS::AnimationState& state) {
            auto&& pNode = state.GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>();
            if (!pNode) {
                return;
            }

            const uint32_t stateIndex = state.GetStateIndex();
            auto&& transitions = state.GetTransitions();

            for (uint32_t transitionIndex = 0; transitionIndex < transitions.size(); ++transitionIndex) {
                auto&& pTransition = transitions[transitionIndex];
                auto&& pTargetState = pTransition ? pMachine->GetStateOrNull(static_cast<uint32_t>(pTransition->GetTargetIndex())) : nullptr;
                auto&& pTargetNode = pTargetState ? pTargetState->GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>() : nullptr;
                if (!pTargetNode) {
                    continue;
                }

                const bool hasRuntime = pRuntime && stateIndex < pRuntime->transitions.size() && transitionIndex < pRuntime->transitions[stateIndex].size();

                auto&& pLink = pNode->LinkTo(pTargetNode, 0, 0);
                pLink->SetProgress(hasRuntime ? pTransition->GetProgress(pRuntime->transitions[stateIndex][transitionIndex]) : 0.f);
                pLink->SetActive(hasRuntime && pRuntime->transitions[stateIndex][transitionIndex].isActive);
                pLink->SetUserData(pTransition.Get());
            }
        });
    }

    void AnimatorStateMachineView::SyncVisualToLogic(SR_ANIMATIONS_NS::AnimationStateMachine& machine) {
        machine.ForEachState([](SR_ANIMATIONS_NS::AnimationState& state) {
            if (auto&& pNode = state.GetUserData<SR_IMMEDIATE_GUI_NS::NodeInstance>()) {
                state.SetEditorPosition(pNode->GetPosition());
            }
        });
    }

    SR_UTILS_NS::SRClass* AnimatorStateMachineView::GetSelectedObject(const SR_IMMEDIATE_GUI_NS::NodeEditorInstance& editor) const {
        auto&& selectedNodes = editor.GetSelectedNodes();
        auto&& selectedLinks = editor.GetSelectedLinks();

        if (selectedNodes.size() == 1) {
            return static_cast<SR_ANIMATIONS_NS::AnimationState*>(selectedNodes.front()->GetUserData());
        }

        if (selectedLinks.size() == 1) {
            return static_cast<SR_ANIMATIONS_NS::AnimationStateTransition*>(selectedLinks.front()->GetUserData());
        }

        return nullptr;
    }

    uint32_t AnimatorStateMachineView::TakeOpenedState() {
        const uint32_t index = m_openedState;
        m_openedState = SR_ID_INVALID;
        return index;
    }

    void AnimatorStateMachineView::DrawCreateStateMenu(SR_ANIMATIONS_NS::AnimationStateMachine& machine, const SR_MATH_NS::FVector2& popupPos) {
        if (m_stateTypes.empty()) {
            auto&& factory = SR_UTILS_NS::Factory::Instance();
            for (auto&& name : factory.GetInheritances(SR_ANIMATIONS_NS::AnimationState::GetClassStaticName())) {
                auto&& pMeta = factory.GetType(name);
                if (pMeta && !pMeta->IsAbstract() && !pMeta->IsHidden()) {
                    m_stateTypes.emplace_back(name);
                }
            }
        }

        SR_IMMEDIATE_GUI_NS::InputText("##StateSearch", &m_search);
        SR_IMMEDIATE_GUI_NS::Separator();

        for (auto&& type : m_stateTypes) {
            if (!m_search.empty() && !SR_UTILS_NS::StringUtils::CheckSearchMatch(m_search, type.ToStringView())) {
                continue;
            }

            if (!SR_IMMEDIATE_GUI_NS::MenuItem(type.c_str())) {
                continue;
            }

            auto&& pState = SR_UTILS_NS::Factory::Instance().Create<SR_ANIMATIONS_NS::AnimationState>(type);
            if (!pState) {
                continue;
            }

            m_onBeforeChange();
            machine.AddState(pState.Get());
            pState->SetEditorPosition(SR_IMMEDIATE_GUI_NS::NodeEditor::ScreenToCanvas(popupPos));
        }
    }
}

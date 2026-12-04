//
// Created by Monika on 14.01.2023.
//

#ifndef SR_ENGINE_GUI_ANIMATOR_EDITOR_H
#define SR_ENGINE_GUI_ANIMATOR_EDITOR_H

#include <Engine/stdInclude.h>

#include <Graphics/GUI/NodeWidget.h>
#include <Graphics/Animations/AnimationGraph.h>

#include <Utils/Resources/Asset.h>
#include <Utils/Types/RefObject.h>

namespace SR_ANIMATIONS_NS {
    class Animator;
    class AnimationStateMachine;
    struct AnimationStateMachineRuntime;
}

namespace SR_CORE_GUI_NS {
    class ObjectPropertyDrawer;

    class AnimatorEditor : public SR_GRAPH_GUI_NS::NodeWidget {
        SR_CLASS()
        using Super = SR_GRAPH_GUI_NS::NodeWidget;
        enum class Tab : uint8_t {
            Graph,
            StateMachine
        };
    public:
        AnimatorEditor();
        ~AnimatorEditor() override;

    public:
        /// Копия графа из файла, правки попадают в файл при сохранении
        void Inspect(const SR_UTILS_NS::Path& path);
        /// Live-режим: граф Animator (из файла или встроенный) правится на месте
        void InspectAnimator(const SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator>& pAnimator);
        void Init() override;

    protected:
        void DrawNodeEditor() override;
        void DrawInspectPanel() override;

        void TopPanelSave() override;
        void TopPanelOpen() override;

        void SyncLogicToVisual();
        void SyncVisualToLogic();

        void OnNodeTypeSelected(SR_UTILS_NS::StringAtom type, SR_MATH_NS::FVector2 pos) override;

        SR_NODISCARD bool IsStateMachineActive() const { return m_tab == Tab::StateMachine && m_pActiveStateMachine; }
        /// Состояние машины в экземпляре графа инспектируемого Animator, nullptr вне live-режима
        SR_NODISCARD SR_ANIMATIONS_NS::AnimationStateMachineRuntime* GetActiveMachineRuntime();
        /// Машина ноды графа или вложенная в ней по m_subMachinePath; неразрешимый хвост пути отбрасывается
        SR_NODISCARD SR_ANIMATIONS_NS::AnimationStateMachine* GetActiveMachine();
        void DrawMachineBreadcrumbs();

        void ResetActive();
        void SetActiveAsset(const SR_ANIMATIONS_NS::AnimationGraphAsset::Ptr& pAsset);

    protected:
        SR_ANIMATIONS_NS::AnimationGraph::Ptr m_pActiveGraph;
        /// nullptr у встроенного графа: он сохраняется вместе со сценой или префабом
        SR_ANIMATIONS_NS::AnimationGraphAsset::Ptr m_pActiveAsset;
        SR_HTYPES_NS::Ref<SR_ANIMATIONS_NS::Animator> m_animator;
        SR_HTYPES_NS::WeakRef<SR_ANIMATIONS_NS::AnimationGraphNodeStateMachine> m_pActiveStateMachine;
        /// индексы стейтов-вложенных машин от машины ноды графа до открытой
        SR_UTILS_NS::Vector<uint32_t> m_subMachinePath;

        SR_HTYPES_NS::Ref<ObjectPropertyDrawer> m_propertyDrawer;
        SR_UTILS_NS::Subscription m_doInspectEntitySubscription;
        SR_UTILS_NS::Subscription m_onCommandUndoSubscription;
        SR_UTILS_NS::Subscription m_onCommandRedoSubscription;
        SR_UTILS_NS::String m_backgroundText;

        bool m_skipInspect = false;
        bool m_skipSync = false;
        bool m_live = false;

        Tab m_tab = Tab::Graph;
        Tab m_nodeSearchTabCached = Tab::Graph;

    };
}

#endif //SR_ENGINE_GUI_ANIMATOR_EDITOR_H

//
// Created by Monika on 04.12.2026.
//

#ifndef SR_ENGINE_CORE_GUI_ANIMATOR_STATE_MACHINE_VIEW_H
#define SR_ENGINE_CORE_GUI_ANIMATOR_STATE_MACHINE_VIEW_H

#include <Engine/stdInclude.h>

#include <ImmediateGUI/GUI/NodeEditor.h>

#include <Utils/Types/Function.h>

namespace SR_ANIMATIONS_NS {
    class AnimationStateMachine;
    struct AnimationStateMachineRuntime;
}

namespace SR_CORE_GUI_NS {
    /// Стейт-машина на холсте редактора узлов: стейты, переходы, создание и удаление, прогресс живого экземпляра
    class AnimatorStateMachineView final : public SR_UTILS_NS::NonCopyable {
    public:
        using ChangeCallback = SR_HTYPES_NS::Function<void()>;

    public:
        /// Пересоздаёт узлы холста по машине; onBeforeChange вызывается перед каждой правкой машины
        void SyncLogicToVisual(SR_IMMEDIATE_GUI_NS::NodeEditorInstance& editor, SR_ANIMATIONS_NS::AnimationStateMachine& machine,
            SR_ANIMATIONS_NS::AnimationStateMachineRuntime* pRuntime, const ChangeCallback& onBeforeChange);
        void SyncVisualToLogic(SR_ANIMATIONS_NS::AnimationStateMachine& machine);

        /// Выделенный стейт или переход, nullptr - выделено не одно из них
        SR_NODISCARD SR_UTILS_NS::SRClass* GetSelectedObject(const SR_IMMEDIATE_GUI_NS::NodeEditorInstance& editor) const;

        /// Индекс стейта с вложенной машиной или графом, открытого двойным кликом; после вызова сбрасывается
        SR_NODISCARD uint32_t TakeOpenedState();

    private:
        void DrawCreateStateMenu(SR_ANIMATIONS_NS::AnimationStateMachine& machine, const SR_MATH_NS::FVector2& popupPos);

    private:
        ChangeCallback m_onBeforeChange;
        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> m_stateTypes;
        SR_UTILS_NS::String m_search;
        uint32_t m_openedState = SR_ID_INVALID;

    };
}

#endif //SR_ENGINE_CORE_GUI_ANIMATOR_STATE_MACHINE_VIEW_H

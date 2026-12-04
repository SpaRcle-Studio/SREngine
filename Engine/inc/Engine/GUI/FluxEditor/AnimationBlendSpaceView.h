//
// Created by Monika on 04.12.2026.
//

#ifndef SR_ENGINE_GUI_ANIMATION_BLEND_SPACE_VIEW_H
#define SR_ENGINE_GUI_ANIMATION_BLEND_SPACE_VIEW_H

#include <Engine/stdInclude.h>

#include <Graphics/Animations/AnimationBlendSpaceNodes.h>

#include <Utils/Types/Function.h>

namespace SR_CORE_GUI_NS {
    class AnimationBlendSpaceView final : public SR_UTILS_NS::NonCopyable {
    public:
        using ChangeCallback = SR_HTYPES_NS::Function<void()>;

    public:
        /// pRuntime - рантайм узла в инспектируемом Animator, nullptr вне live-режима.
        /// onBeforeChange вызывается перед первым изменением позиции точки
        void Draw(SR_ANIMATIONS_NS::AnimationBlendSpaceNode& node, const SR_ANIMATIONS_NS::AnimationBlendSpaceRuntime* pRuntime, const ChangeCallback& onBeforeChange);

    private:
        struct Bounds {
            SR_MATH_NS::FVector2 min;
            SR_MATH_NS::FVector2 max;
        };

        SR_NODISCARD static Bounds ComputeBounds(const SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationBlendSample>& samples, bool is2D);

    private:
        const SR_ANIMATIONS_NS::AnimationBlendSpaceNode* m_pDraggedNode = nullptr;
        uint32_t m_draggedSample = SR_ID_INVALID;
        /// границы поля, зафиксированные на время перетаскивания
        Bounds m_dragBounds;

    };
}

#endif //SR_ENGINE_GUI_ANIMATION_BLEND_SPACE_VIEW_H

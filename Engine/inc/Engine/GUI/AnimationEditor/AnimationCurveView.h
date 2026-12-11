//
// Created by Monika on 12.12.2026.
//

#ifndef SR_ENGINE_GUI_ANIMATION_CURVE_VIEW_H
#define SR_ENGINE_GUI_ANIMATION_CURVE_VIEW_H

#include <Engine/GUI/AnimationEditor/AnimationTimelineView.h>

namespace SR_CORE_GUI_NS {
    /// График кривой свойства на шкале времени таймлайна: ключи перетаскиваются по времени и значению,
    /// у ключа Cubic - ручки тангентов, двойной клик добавляет ключ под курсором
    class AnimationCurveView final : public SR_UTILS_NS::NonCopyable {
    public:
        using ChangeCallback = AnimationTimelineView::ChangeCallback;

    public:
        /// Шкала времени берётся у таймлайна (left/right - экранные границы шкалы), высота - size.y
        AnimationEditResult Draw(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, const AnimationTimeAxis& axis,
            AnimationEditorSelection& selection, float_t snap, float_t height, const ChangeCallback& onBeforeChange);

    private:
        enum class DragTarget : uint8_t {
            None, Key, InTangent, OutTangent
        };

        void UpdateRange(const SR_ANIMATIONS_NS::AnimationCurve& curve, const AnimationTimeAxis& axis);
        SR_NODISCARD float_t ToY(float_t value) const noexcept;
        SR_NODISCARD float_t ToValue(float_t y) const noexcept;
        SR_NODISCARD SR_MATH_NS::FVector2 GetHandle(const AnimationTimeAxis& axis, const SR_ANIMATIONS_NS::AnimationCurveKey& key, bool isOut) const;

    private:
        float_t m_top = 0.f;
        float_t m_bottom = 1.f;
        float_t m_minValue = 0.f;
        float_t m_maxValue = 1.f;
        DragTarget m_drag = DragTarget::None;
        SR_UTILS_NS::String m_label;

    };
}

#endif //SR_ENGINE_GUI_ANIMATION_CURVE_VIEW_H

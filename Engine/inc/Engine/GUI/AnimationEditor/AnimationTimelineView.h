//
// Created by Monika on 12.12.2026.
//

#ifndef SR_ENGINE_GUI_ANIMATION_TIMELINE_VIEW_H
#define SR_ENGINE_GUI_ANIMATION_TIMELINE_VIEW_H

#include <Engine/GUI/AnimationEditor/AnimationTrackModel.h>

#include <Utils/Types/Function.h>

namespace SR_CORE_GUI_NS {
    /// Время по горизонтали: таймлайн и редактор кривой используют одну шкалу
    struct AnimationTimeAxis {
        SR_NODISCARD float_t ToX(float_t time) const noexcept;
        SR_NODISCARD float_t ToTime(float_t x) const noexcept;

        float_t start = 0.f;
        float_t end = 1.f;
        float_t left = 0.f;
        float_t right = 1.f;
    };

    struct AnimationEditorSelection {
        SR_NODISCARD bool HasKey() const noexcept { return hasTrack && key != SR_ID_INVALID; }
        void Select(const AnimationTrackRef& selectedTrack, uint32_t selectedKey) noexcept;
        void Clear() noexcept;

        AnimationTrackRef track;
        uint32_t key = SR_ID_INVALID;
        bool hasTrack = false;
    };

    struct AnimationEditResult {
        bool isChanged = false;
        bool isBoneTracksChanged = false;
        bool isTimeChanged = false;
    };

    /// Дорожки клипа слева, их ключи на шкале времени справа, линейка сверху. Клик по линейке ставит время,
    /// ключ перетаскивается по времени, двойной клик по дорожке добавляет ключ, ПКМ - удаление и интерполяция
    class AnimationTimelineView final : public SR_UTILS_NS::NonCopyable {
    public:
        using ChangeCallback = SR_HTYPES_NS::Function<void()>;

    public:
        /// snap - шаг времени при перетаскивании и добавлении (0 - без шага). onBeforeChange вызывается перед каждым изменением клипа
        AnimationEditResult Draw(SR_ANIMATIONS_NS::AnimationClipData& clip, const SR_UTILS_NS::Vector<AnimationTrackRef>& tracks, AnimationTimeAxis& axis,
            AnimationEditorSelection& selection, float_t& time, float_t snap, const SR_MATH_NS::FVector2& size, const ChangeCallback& onBeforeChange);

        SR_NODISCARD static float_t GetLabelWidth() noexcept { return 280.f; }

    private:
        SR_NODISCARD static float_t Snap(float_t time, float_t snap) noexcept;
        void DrawRuler(void* pDrawList, const AnimationTimeAxis& axis, const SR_MATH_NS::FVector2& min, const SR_MATH_NS::FVector2& max, float_t time);
        SR_NODISCARD uint32_t FindKey(const SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, const AnimationTimeAxis& axis, float_t mouseX) const;
        AnimationEditResult DrawKeyMenu(SR_ANIMATIONS_NS::AnimationClipData& clip, AnimationEditorSelection& selection, const ChangeCallback& onBeforeChange);
        AnimationEditResult DrawTrackMenu(SR_ANIMATIONS_NS::AnimationClipData& clip, AnimationEditorSelection& selection, const ChangeCallback& onBeforeChange);

    private:
        bool m_isDraggingKey = false;
        bool m_isScrubbing = false;
        /// время ключа минус время под курсором в момент захвата: ключ не прыгает под курсор
        float_t m_dragOffset = 0.f;
        SR_UTILS_NS::String m_label;

    };
}

#endif //SR_ENGINE_GUI_ANIMATION_TIMELINE_VIEW_H

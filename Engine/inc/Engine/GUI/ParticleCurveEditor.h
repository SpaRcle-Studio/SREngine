//
// Created by Monika on 30.11.2026.
//

#ifndef SR_ENGINE_GUI_PARTICLE_CURVE_EDITOR_H
#define SR_ENGINE_GUI_PARTICLE_CURVE_EDITOR_H

#include <Engine/stdInclude.h>

#include <Graphics/Particles/ParticleValues.h>

#include <Utils/Types/Function.h>

namespace SR_CORE_GUI_NS {
    struct ParticleEditResult {
        bool isChanged = false;
        bool isDrag = false;
    };

    /// График кривой частиц на [0, 1]: ключи перетаскиваются, двойной клик добавляет ключ,
    /// контекстное меню удаляет ключ и задаёт форму кривой
    class ParticleCurveEditor final {
    public:
        using BeforeChangeFn = SR_HTYPES_NS::Function<void(bool drag)>;

    public:
        /// pSecond - вторая граница случайного значения: рисуется вместе с первой, область между ними закрашена
        ParticleEditResult Draw(const char* id, SR_GRAPH_NS::ParticleCurve& first, SR_GRAPH_NS::ParticleCurve* pSecond,
            const SR_MATH_NS::FVector2& size, const BeforeChangeFn& onBeforeChange);

    private:
        struct KeyRef {
            SR_NODISCARD bool IsValid() const noexcept { return curve >= 0 && key >= 0; }

            int32_t curve = -1;
            int32_t key = -1;
        };

        enum class CurveShape : uint8_t {
            Constant, LinearUp, LinearDown, EaseIn, EaseOut, Bell
        };

    private:
        void UpdateRange(const SR_GRAPH_NS::ParticleCurve& first, const SR_GRAPH_NS::ParticleCurve* pSecond);
        void DrawCurves(void* pDrawList, SR_GRAPH_NS::ParticleCurve* const* pCurves, uint32_t curvesCount, const KeyRef& hoveredKey);
        ParticleEditResult DrawContextMenu(SR_GRAPH_NS::ParticleCurve* const* pCurves, const BeforeChangeFn& onBeforeChange);

        SR_NODISCARD SR_MATH_NS::FVector2 ToScreen(float_t time, float_t value) const;
        SR_NODISCARD SR_MATH_NS::FVector2 ToCurve(const SR_MATH_NS::FVector2& screen) const;
        SR_NODISCARD KeyRef FindKey(SR_GRAPH_NS::ParticleCurve* const* pCurves, uint32_t curvesCount, const SR_MATH_NS::FVector2& mouse) const;
        SR_NODISCARD int32_t FindNearestCurve(SR_GRAPH_NS::ParticleCurve* const* pCurves, uint32_t curvesCount, const SR_MATH_NS::FVector2& mouse) const;

        static void ApplyShape(SR_GRAPH_NS::ParticleCurve& curve, CurveShape shape);
        static void InsertKey(SR_GRAPH_NS::ParticleCurve& curve, float_t time, float_t value);

    private:
        SR_MATH_NS::FVector2 m_min;
        SR_MATH_NS::FVector2 m_max;
        float_t m_minValue = 0.f;
        float_t m_maxValue = 1.f;

        KeyRef m_dragKey;
        KeyRef m_contextKey;
        int32_t m_contextCurve = 0;
        bool m_wasMouseDown = false;

        SR_UTILS_NS::String m_label;

    };
}

#endif //SR_ENGINE_GUI_PARTICLE_CURVE_EDITOR_H

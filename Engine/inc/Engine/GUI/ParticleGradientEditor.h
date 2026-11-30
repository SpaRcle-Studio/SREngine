//
// Created by Monika on 30.11.2026.
//

#ifndef SR_ENGINE_GUI_PARTICLE_GRADIENT_EDITOR_H
#define SR_ENGINE_GUI_PARTICLE_GRADIENT_EDITOR_H

#include <Engine/GUI/ParticleCurveEditor.h>

namespace SR_CORE_GUI_NS {
    /// Полоса градиента частиц на [0, 1] с маркерами ключей: маркеры перетаскиваются, двойной клик добавляет ключ,
    /// контекстное меню удаляет. Время и цвет выбранного ключа правятся под полосой
    class ParticleGradientEditor final {
    public:
        using BeforeChangeFn = ParticleCurveEditor::BeforeChangeFn;

    public:
        ParticleEditResult Draw(const char* id, SR_GRAPH_NS::ParticleGradient& gradient, float_t width, const BeforeChangeFn& onBeforeChange);

    private:
        void DrawGradient(void* pDrawList, const SR_GRAPH_NS::ParticleGradient& gradient, int32_t hoveredKey) const;
        ParticleEditResult DrawSelectedKey(SR_GRAPH_NS::ParticleGradient& gradient, float_t width, const BeforeChangeFn& onBeforeChange);

        SR_NODISCARD int32_t FindKey(const SR_GRAPH_NS::ParticleGradient& gradient, const SR_MATH_NS::FVector2& mouse) const;
        SR_NODISCARD float_t ToTime(float_t screenX) const;
        SR_NODISCARD float_t ToScreenX(float_t time) const;

    private:
        SR_MATH_NS::FVector2 m_min;
        SR_MATH_NS::FVector2 m_max;
        float_t m_barBottom = 0.f;

        int32_t m_selectedKey = -1;
        int32_t m_dragKey = -1;
        int32_t m_contextKey = -1;
        bool m_wasMouseDown = false;

    };
}

#endif //SR_ENGINE_GUI_PARTICLE_GRADIENT_EDITOR_H

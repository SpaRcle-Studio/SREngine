//
// Created by Monika on 30.11.2026.
//

#ifndef SR_ENGINE_GUI_PARTICLE_PROPERTY_DRAWERS_H
#define SR_ENGINE_GUI_PARTICLE_PROPERTY_DRAWERS_H

#include <Engine/GUI/PropertyDrawer.h>
#include <Engine/GUI/ParticleCurveEditor.h>
#include <Engine/GUI/ParticleGradientEditor.h>

namespace SR_CORE_GUI_NS {
    /// Значение модуля частиц: режим, константы или кривые на графике
    class ParticleMinMaxCurvePropertyDrawer : public PropertyDrawerBase {
        SR_CLASS()
    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;

    private:
        ParticleCurveEditor m_curveEditor;

    };

    /// Цвет модуля частиц: режим, цвета или градиенты
    class ParticleMinMaxGradientPropertyDrawer : public PropertyDrawerBase {
        SR_CLASS()
    public:
        PropertyDrawerFeedback Draw(const PropertyDrawerContext& context) override;

    private:
        ParticleGradientEditor m_minEditor;
        ParticleGradientEditor m_maxEditor;

    };
}

#endif //SR_ENGINE_GUI_PARTICLE_PROPERTY_DRAWERS_H

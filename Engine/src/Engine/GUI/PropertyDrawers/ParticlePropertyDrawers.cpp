//
// Created by Monika on 30.11.2026.
//

#include <Engine/GUI/PropertyDrawers/ParticlePropertyDrawers.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

#include <Utils/Reflection/Value.h>

#include <Codegen/ParticlePropertyDrawers.generated.hpp>

namespace SR_CORE_GUI_NS {
    static constexpr float_t ParticleCurveGraphHeight = 90.f;
    static constexpr float_t ParticleFieldSpacing = 4.f;

    /// Кнопка с именем свойства сбрасывает значение, как у остальных полей инспектора. true - значение сброшено
    static bool DrawParticleTitle(const PropertyDrawerContext& context) {
        if (context.pValue) {
            return false;
        }

        return SR_IMMEDIATE_GUI_NS::Button(context.GetPropertyDisplayName().c_str(), SR_MATH_NS::FVector2(context.fieldTitleWidth, context.fieldHeight));
    }

    static float_t GetParticleModeWidth(const PropertyDrawerContext& context) {
        return SR_MIN(context.fieldWidth * 0.35f, 120.f);
    }

    /// Строка под полем: на всю ширину свойства, но не шире окна - иначе уходит под полосу прокрутки
    static float_t GetParticleFullWidth(const PropertyDrawerContext& context) {
        const float_t width = context.pValue ? context.fieldWidth : context.fieldTitleWidth + context.fieldWidth;
        return SR_MAX(SR_MIN(width, SR_IMMEDIATE_GUI_NS::GetContentRegionAvail().x), 1.f);
    }

    template<typename Mode, SR_UTILS_NS::SizeType Count> static bool DrawParticleModeCombo(Mode& mode, const std::array<const char*, Count>& names, float_t width) {
        bool isChanged = false;
        const auto current = static_cast<SR_UTILS_NS::SizeType>(mode);

        SR_IMMEDIATE_GUI_NS::PushItemWidth(width);
        if (SR_IMMEDIATE_GUI_NS::BeginCombo("##Mode", current < Count ? names[current] : "?")) {
            for (SR_UTILS_NS::SizeType i = 0; i < Count; ++i) {
                if (SR_IMMEDIATE_GUI_NS::Selectable(names[i], i == current) && i != current) {
                    mode = static_cast<Mode>(i);
                    isChanged = true;
                }
            }
            SR_IMMEDIATE_GUI_NS::EndCombo();
        }
        SR_IMMEDIATE_GUI_NS::PopItemWidth();

        return isChanged;
    }

    PropertyDrawerFeedback ParticleMinMaxCurvePropertyDrawer::Draw(const PropertyDrawerContext& context) {
        PropertyDrawerFeedback feedback;

        SR_UTILS_NS::Reflection::Value value = context.GetValue();
        auto&& pValue = value.Cast<SR_GRAPH_NS::ParticleMinMaxCurve>();
        if (!pValue) {
            SRHalt("ParticleMinMaxCurvePropertyDrawer can only be used with ParticleMinMaxCurve type!");
            return feedback;
        }

        SR_IMMEDIATE_GUI_NS::PushID(context.pUID);
        SR_IMMEDIATE_GUI_NS::PushID(context.GetPropertyName().ToCStr());

        const ParticleCurveEditor::BeforeChangeFn beforeChange = [&context, &feedback](bool drag) {
            if (context.onBeforeChangeCallback) {
                context.onBeforeChangeCallback(drag);
            }
            feedback.isChanged = true;
            feedback.isDrag |= drag;
        };

        if (DrawParticleTitle(context)) {
            auto&& reset = context.GetProperty().GetResetValue() ? context.GetProperty().GetResetValue() : context.GetProperty().GetDefaultValue();
            SetReflectedValue(context, feedback, reset.Copy());
            SR_IMMEDIATE_GUI_NS::PopID();
            SR_IMMEDIATE_GUI_NS::PopID();
            return feedback;
        }
        if (!context.pValue) {
            DrawTitleContextMenu(context, feedback);
            SR_IMMEDIATE_GUI_NS::SameLine();
        }

        auto&& curve = *pValue;

        static constexpr std::array<const char*, 4> modeNames = { "Constant", "Random", "Curve", "Random curves" };

        const float_t modeWidth = GetParticleModeWidth(context);
        auto mode = curve.mode;
        if (DrawParticleModeCombo(mode, modeNames, modeWidth)) {
            beforeChange(false);
            curve.mode = mode;

            /// Кривая из константы: форма единичная, величина переходит в множитель
            if (curve.IsCurveMode() && curve.curveMin.keys.empty()) {
                curve.curveMin = SR_GRAPH_NS::ParticleCurve::Linear(1.f, 1.f);
                curve.multiplier = SR_EQUALS(curve.constantMin, 0.f) ? 1.f : curve.constantMin;
            }
            if (curve.mode == SR_GRAPH_NS::ParticleCurveMode::RandomBetweenCurves && curve.curveMax.keys.empty()) {
                curve.curveMax = curve.curveMin;
            }
        }

        SR_IMMEDIATE_GUI_NS::SameLine(0.f, ParticleFieldSpacing);

        const float_t restWidth = SR_MAX(context.fieldWidth - modeWidth - ParticleFieldSpacing, 1.f);

        switch (curve.mode) {
            case SR_GRAPH_NS::ParticleCurveMode::Constant: {
                float_t constant = curve.constantMin;
                SR_IMMEDIATE_GUI_NS::PushItemWidth(restWidth);
                if (SR_IMMEDIATE_GUI_NS::DragFloat("##Constant", &constant, 0.01f)) {
                    beforeChange(true);
                    curve.constantMin = constant;
                }
                SR_IMMEDIATE_GUI_NS::PopItemWidth();
                break;
            }
            case SR_GRAPH_NS::ParticleCurveMode::RandomBetweenConstants: {
                const float_t halfWidth = SR_MAX((restWidth - ParticleFieldSpacing) * 0.5f, 1.f);
                float_t minimum = curve.constantMin;
                float_t maximum = curve.constantMax;

                SR_IMMEDIATE_GUI_NS::PushItemWidth(halfWidth);
                if (SR_IMMEDIATE_GUI_NS::DragFloat("##Min", &minimum, 0.01f)) {
                    beforeChange(true);
                    curve.constantMin = minimum;
                }
                SR_IMMEDIATE_GUI_NS::SameLine(0.f, ParticleFieldSpacing);
                if (SR_IMMEDIATE_GUI_NS::DragFloat("##Max", &maximum, 0.01f)) {
                    beforeChange(true);
                    curve.constantMax = maximum;
                }
                SR_IMMEDIATE_GUI_NS::PopItemWidth();
                break;
            }
            default: {
                float_t multiplier = curve.multiplier;
                SR_IMMEDIATE_GUI_NS::PushItemWidth(restWidth);
                if (SR_IMMEDIATE_GUI_NS::DragFloat("##Multiplier", &multiplier, 0.01f, 0.f, 0.f, "x %.3f")) {
                    beforeChange(true);
                    curve.multiplier = multiplier;
                }
                SR_IMMEDIATE_GUI_NS::PopItemWidth();

                const bool isRandom = curve.mode == SR_GRAPH_NS::ParticleCurveMode::RandomBetweenCurves;
                const SR_MATH_NS::FVector2 graphSize(GetParticleFullWidth(context), ParticleCurveGraphHeight);
                m_curveEditor.Draw("##Curve", curve.curveMin, isRandom ? &curve.curveMax : nullptr, graphSize, beforeChange);
                break;
            }
        }

        SetValue(context, feedback, value);

        SR_IMMEDIATE_GUI_NS::PopID();
        SR_IMMEDIATE_GUI_NS::PopID();

        return feedback;
    }

    PropertyDrawerFeedback ParticleMinMaxGradientPropertyDrawer::Draw(const PropertyDrawerContext& context) {
        PropertyDrawerFeedback feedback;

        SR_UTILS_NS::Reflection::Value value = context.GetValue();
        auto&& pValue = value.Cast<SR_GRAPH_NS::ParticleMinMaxGradient>();
        if (!pValue) {
            SRHalt("ParticleMinMaxGradientPropertyDrawer can only be used with ParticleMinMaxGradient type!");
            return feedback;
        }

        SR_IMMEDIATE_GUI_NS::PushID(context.pUID);
        SR_IMMEDIATE_GUI_NS::PushID(context.GetPropertyName().ToCStr());

        const ParticleGradientEditor::BeforeChangeFn beforeChange = [&context, &feedback](bool drag) {
            if (context.onBeforeChangeCallback) {
                context.onBeforeChangeCallback(drag);
            }
            feedback.isChanged = true;
            feedback.isDrag |= drag;
        };

        if (DrawParticleTitle(context)) {
            auto&& reset = context.GetProperty().GetResetValue() ? context.GetProperty().GetResetValue() : context.GetProperty().GetDefaultValue();
            SetReflectedValue(context, feedback, reset.Copy());
            SR_IMMEDIATE_GUI_NS::PopID();
            SR_IMMEDIATE_GUI_NS::PopID();
            return feedback;
        }
        if (!context.pValue) {
            DrawTitleContextMenu(context, feedback);
            SR_IMMEDIATE_GUI_NS::SameLine();
        }

        auto&& gradient = *pValue;

        static constexpr std::array<const char*, 4> modeNames = { "Color", "Random", "Gradient", "Random gradients" };

        const float_t modeWidth = GetParticleModeWidth(context);
        auto mode = gradient.mode;
        if (DrawParticleModeCombo(mode, modeNames, modeWidth)) {
            beforeChange(false);
            gradient.mode = mode;

            if (gradient.IsGradientMode() && gradient.gradientMin.keys.empty()) {
                gradient.gradientMin.keys.emplace_back(0.f, gradient.colorMin);
                gradient.gradientMin.keys.emplace_back(1.f, gradient.colorMin);
            }
            if (gradient.mode == SR_GRAPH_NS::ParticleGradientMode::RandomBetweenGradients && gradient.gradientMax.keys.empty()) {
                gradient.gradientMax = gradient.gradientMin;
            }
        }

        SR_IMMEDIATE_GUI_NS::SameLine(0.f, ParticleFieldSpacing);

        const float_t restWidth = SR_MAX(context.fieldWidth - modeWidth - ParticleFieldSpacing, 1.f);

        switch (gradient.mode) {
            case SR_GRAPH_NS::ParticleGradientMode::Color: {
                SR_MATH_NS::FColor color = gradient.colorMin;
                SR_IMMEDIATE_GUI_NS::PushItemWidth(restWidth);
                if (SR_IMMEDIATE_GUI_NS::ColorEditAlpha("##Color", color, SR_IMMEDIATE_GUI_NS::ColorEditFlags::DefaultOptions)) {
                    beforeChange(true);
                    gradient.colorMin = color;
                }
                SR_IMMEDIATE_GUI_NS::PopItemWidth();
                break;
            }
            case SR_GRAPH_NS::ParticleGradientMode::RandomBetweenColors: {
                const float_t halfWidth = SR_MAX((restWidth - ParticleFieldSpacing) * 0.5f, 1.f);
                SR_MATH_NS::FColor minimum = gradient.colorMin;
                SR_MATH_NS::FColor maximum = gradient.colorMax;

                SR_IMMEDIATE_GUI_NS::PushItemWidth(halfWidth);
                if (SR_IMMEDIATE_GUI_NS::ColorEditAlpha("##Min", minimum, SR_IMMEDIATE_GUI_NS::ColorEditFlags::DefaultOptions)) {
                    beforeChange(true);
                    gradient.colorMin = minimum;
                }
                SR_IMMEDIATE_GUI_NS::SameLine(0.f, ParticleFieldSpacing);
                if (SR_IMMEDIATE_GUI_NS::ColorEditAlpha("##Max", maximum, SR_IMMEDIATE_GUI_NS::ColorEditFlags::DefaultOptions)) {
                    beforeChange(true);
                    gradient.colorMax = maximum;
                }
                SR_IMMEDIATE_GUI_NS::PopItemWidth();
                break;
            }
            default: {
                /// Группа держит строки редактора (полоса, маркеры, выбранный ключ) под полосой, а не у левого края окна
                SR_IMMEDIATE_GUI_NS::BeginGroup();
                m_minEditor.Draw("##Min", gradient.gradientMin, restWidth, beforeChange);
                if (gradient.mode == SR_GRAPH_NS::ParticleGradientMode::RandomBetweenGradients) {
                    m_maxEditor.Draw("##Max", gradient.gradientMax, restWidth, beforeChange);
                }
                SR_IMMEDIATE_GUI_NS::EndGroup();
                break;
            }
        }

        SetValue(context, feedback, value);

        SR_IMMEDIATE_GUI_NS::PopID();
        SR_IMMEDIATE_GUI_NS::PopID();

        return feedback;
    }
}

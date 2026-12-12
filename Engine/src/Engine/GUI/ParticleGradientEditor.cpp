//
// Created by Monika on 30.11.2026.
//

#include <Engine/GUI/ParticleGradientEditor.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

namespace SR_CORE_GUI_NS {
    static constexpr float_t ParticleMarkerHalfWidth = 5.f;
    static constexpr float_t ParticleMarkerHeight = 9.f;

    static uint32_t ParticleGradientColor(const SR_MATH_NS::FVector4& color) {
        return SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(color);
    }

    static SR_MATH_NS::FVector4 ParticleKeyColor(const SR_MATH_NS::FColor& color, float_t alpha) {
        return SR_MATH_NS::FVector4(static_cast<float_t>(color.r), static_cast<float_t>(color.g), static_cast<float_t>(color.b), alpha);
    }

    ParticleEditResult ParticleGradientEditor::Draw(const char* id, SR_GRAPH_NS::ParticleGradient& gradient, float_t width, const BeforeChangeFn& onBeforeChange) {
        ParticleEditResult result;

        SR_IMMEDIATE_GUI_NS::PushID(id);

        auto&& keys = gradient.keys;
        if (m_selectedKey >= static_cast<int32_t>(keys.size())) {
            m_selectedKey = -1;
        }

        const float_t barHeight = SR_IMMEDIATE_GUI_NS::GetFrameHeight();
        const SR_MATH_NS::FVector2 size(width, barHeight + (ParticleMarkerHeight + 2.f) * SR_IMMEDIATE_GUI_NS::GetDpiScale());

        m_min = SR_IMMEDIATE_GUI_NS::GetCursorScreenPos();
        m_max = SR_MATH_NS::FVector2(m_min.x + size.x, m_min.y + size.y);
        m_barBottom = m_min.y + barHeight;

        SR_IMMEDIATE_GUI_NS::InvisibleButton("##GradientArea", size);
        const bool isHovered = SR_IMMEDIATE_GUI_NS::IsItemHovered();
        const SR_MATH_NS::FVector2 mouse = SR_IMMEDIATE_GUI_NS::GetMousePos();
        const int32_t hoveredKey = isHovered ? FindKey(gradient, mouse) : -1;

        if (isHovered && SR_IMMEDIATE_GUI_NS::IsMouseReleased(SR_IMMEDIATE_GUI_NS::MouseButton::Right)) {
            m_contextKey = hoveredKey;
        }

        if (SR_IMMEDIATE_GUI_NS::BeginPopupContextItem("##GradientContext")) {
            const bool canDelete = m_contextKey >= 0 && m_contextKey < static_cast<int32_t>(keys.size()) && keys.size() > 1;
            SR_IMMEDIATE_GUI_NS::BeginDisabled(!canDelete);
            if (SR_IMMEDIATE_GUI_NS::MenuItem("Delete key")) {
                if (onBeforeChange) {
                    onBeforeChange(false);
                }
                keys.erase(keys.begin() + m_contextKey);
                m_contextKey = -1;
                m_selectedKey = -1;
                result.isChanged = true;
            }
            SR_IMMEDIATE_GUI_NS::EndDisabled();
            SR_IMMEDIATE_GUI_NS::EndPopup();
        }

        const bool isMouseDown = SR_IMMEDIATE_GUI_NS::IsMouseDown(SR_IMMEDIATE_GUI_NS::MouseButton::Left);
        const bool isPressed = isHovered && isMouseDown && !m_wasMouseDown;
        m_wasMouseDown = isMouseDown;

        if (isPressed && hoveredKey >= 0) {
            m_dragKey = hoveredKey;
            m_selectedKey = hoveredKey;
        }

        if (!isMouseDown) {
            m_dragKey = -1;
        }

        if (m_dragKey >= 0 && m_dragKey < static_cast<int32_t>(keys.size())) {
            const auto index = static_cast<uint64_t>(m_dragKey);
            const float_t minTime = index > 0 ? keys[index - 1].time : 0.f;
            const float_t maxTime = index + 1 < keys.size() ? keys[index + 1].time : 1.f;
            const float_t time = SR_CLAMP(ToTime(mouse.x), minTime, maxTime);

            if (!SR_EQUALS(time, keys[index].time)) {
                if (onBeforeChange) {
                    onBeforeChange(true);
                }
                keys[index].time = time;
                result.isChanged = true;
                result.isDrag = true;
            }
        }

        if (isHovered && hoveredKey < 0 && SR_IMMEDIATE_GUI_NS::IsMouseDoubleClicked(SR_IMMEDIATE_GUI_NS::MouseButton::Left)) {
            const float_t time = SR_CLAMP(ToTime(mouse.x), 0.f, 1.f);
            const SR_MATH_NS::FVector4 color = gradient.Evaluate(time);

            uint64_t index = 0;
            while (index < keys.size() && keys[index].time <= time) {
                ++index;
            }

            if (onBeforeChange) {
                onBeforeChange(false);
            }
            keys.insert(keys.begin() + index, SR_GRAPH_NS::ParticleGradientKey(time, SR_MATH_NS::FColor(color.x, color.y, color.z, color.w)));
            m_selectedKey = static_cast<int32_t>(index);
            result.isChanged = true;
        }

        DrawGradient(SR_IMMEDIATE_GUI_NS::GetWindowDrawList(), gradient, m_dragKey >= 0 ? m_dragKey : hoveredKey);

        const auto keyResult = DrawSelectedKey(gradient, width, onBeforeChange);
        result.isChanged |= keyResult.isChanged;
        result.isDrag |= keyResult.isDrag;

        SR_IMMEDIATE_GUI_NS::PopID();

        return result;
    }

    void ParticleGradientEditor::DrawGradient(void* pDrawList, const SR_GRAPH_NS::ParticleGradient& gradient, int32_t hoveredKey) const {
        auto&& keys = gradient.keys;
        const SR_MATH_NS::FVector2 barMax(m_max.x, m_barBottom);

        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();
        const float_t markerHalfWidth = ParticleMarkerHalfWidth * dpiScale;
        const float_t markerHeight = ParticleMarkerHeight * dpiScale;

        /// Шахматка под полосой показывает прозрачность
        const float_t cell = SR_MAX((m_barBottom - m_min.y) * 0.5f, 2.f * dpiScale);
        const uint32_t darkCell = ParticleGradientColor(SR_MATH_NS::FVector4(0.35f, 0.35f, 0.35f, 1.f));
        const uint32_t lightCell = ParticleGradientColor(SR_MATH_NS::FVector4(0.6f, 0.6f, 0.6f, 1.f));
        uint32_t column = 0;
        for (float_t x = m_min.x; x < m_max.x; x += cell, ++column) {
            const float_t right = SR_MIN(x + cell, m_max.x);
            SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, SR_MATH_NS::FVector2(x, m_min.y), SR_MATH_NS::FVector2(right, m_min.y + cell), column % 2 == 0 ? darkCell : lightCell);
            SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, SR_MATH_NS::FVector2(x, m_min.y + cell), SR_MATH_NS::FVector2(right, m_barBottom), column % 2 == 0 ? lightCell : darkCell);
        }

        if (keys.empty()) {
            SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, m_min, barMax, ParticleGradientColor(SR_MATH_NS::FVector4(1.f, 1.f, 1.f, 1.f)));
        }
        else {
            /// Между ключами градиент линеен, поэтому каждый участок - один прямоугольник с цветами по краям
            float_t left = m_min.x;
            uint32_t leftColor = ParticleGradientColor(ParticleKeyColor(keys.front().color, static_cast<float_t>(keys.front().color.a)));

            for (auto&& key : keys) {
                const float_t right = ToScreenX(key.time);
                const uint32_t rightColor = ParticleGradientColor(ParticleKeyColor(key.color, static_cast<float_t>(key.color.a)));
                if (right > left) {
                    SR_IMMEDIATE_GUI_NS::DrawListAddRectFilledMultiColor(pDrawList, SR_MATH_NS::FVector2(left, m_min.y), SR_MATH_NS::FVector2(right, m_barBottom),
                        leftColor, rightColor, rightColor, leftColor);
                }
                left = right;
                leftColor = rightColor;
            }

            if (m_max.x > left) {
                SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, SR_MATH_NS::FVector2(left, m_min.y), barMax, leftColor);
            }
        }

        SR_IMMEDIATE_GUI_NS::DrawListAddRect(pDrawList, m_min, barMax, ParticleGradientColor(SR_MATH_NS::FVector4(1.f, 1.f, 1.f, 0.2f)));

        for (uint64_t i = 0; i < keys.size(); ++i) {
            const float_t x = ToScreenX(keys[i].time);
            const float_t top = m_barBottom + 1.f * dpiScale;
            const float_t bottom = top + markerHeight;
            const bool isSelected = static_cast<int32_t>(i) == m_selectedKey;
            const bool isHovered = static_cast<int32_t>(i) == hoveredKey;

            const uint32_t outline = isSelected ? ParticleGradientColor(SR_MATH_NS::FVector4(1.f, 0.9f, 0.3f, 1.f))
                : ParticleGradientColor(SR_MATH_NS::FVector4(0.9f, 0.9f, 0.9f, isHovered ? 1.f : 0.7f));

            SR_IMMEDIATE_GUI_NS::DrawListAddTriangleFilled(pDrawList,
                SR_MATH_NS::FVector2(x, top - 1.f * dpiScale),
                SR_MATH_NS::FVector2(x + markerHalfWidth + 1.5f * dpiScale, bottom + 1.f * dpiScale),
                SR_MATH_NS::FVector2(x - markerHalfWidth - 1.5f * dpiScale, bottom + 1.f * dpiScale),
                outline);
            SR_IMMEDIATE_GUI_NS::DrawListAddTriangleFilled(pDrawList,
                SR_MATH_NS::FVector2(x, top + 1.5f * dpiScale),
                SR_MATH_NS::FVector2(x + markerHalfWidth, bottom),
                SR_MATH_NS::FVector2(x - markerHalfWidth, bottom),
                ParticleGradientColor(ParticleKeyColor(keys[i].color, 1.f)));
        }
    }

    ParticleEditResult ParticleGradientEditor::DrawSelectedKey(SR_GRAPH_NS::ParticleGradient& gradient, float_t width, const BeforeChangeFn& onBeforeChange) {
        ParticleEditResult result;

        auto&& keys = gradient.keys;
        if (m_selectedKey < 0 || m_selectedKey >= static_cast<int32_t>(keys.size())) {
            return result;
        }

        const auto index = static_cast<uint64_t>(m_selectedKey);
        auto&& key = keys[index];

        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();
        const float_t timeWidth = SR_MIN(70.f * dpiScale, width * 0.3f);

        float_t time = key.time;
        SR_IMMEDIATE_GUI_NS::PushItemWidth(timeWidth);
        if (SR_IMMEDIATE_GUI_NS::DragFloat("##KeyTime", &time, 0.005f, 0.f, 1.f, "%.3f")) {
            const float_t minTime = index > 0 ? keys[index - 1].time : 0.f;
            const float_t maxTime = index + 1 < keys.size() ? keys[index + 1].time : 1.f;
            if (onBeforeChange) {
                onBeforeChange(true);
            }
            key.time = SR_CLAMP(time, minTime, maxTime);
            result.isChanged = true;
            result.isDrag = true;
        }
        SR_IMMEDIATE_GUI_NS::PopItemWidth();

        SR_IMMEDIATE_GUI_NS::SameLine();

        SR_MATH_NS::FColor color = key.color;
        SR_IMMEDIATE_GUI_NS::PushItemWidth(SR_MAX(width - timeWidth - 4.f * dpiScale, 1.f));
        if (SR_IMMEDIATE_GUI_NS::ColorEditAlpha("##KeyColor", color, SR_IMMEDIATE_GUI_NS::ColorEditFlags::DefaultOptions)) {
            if (onBeforeChange) {
                onBeforeChange(true);
            }
            key.color = color;
            result.isChanged = true;
            result.isDrag = true;
        }
        SR_IMMEDIATE_GUI_NS::PopItemWidth();

        return result;
    }

    int32_t ParticleGradientEditor::FindKey(const SR_GRAPH_NS::ParticleGradient& gradient, const SR_MATH_NS::FVector2& mouse) const {
        int32_t nearest = -1;
        float_t nearestDistance = (ParticleMarkerHalfWidth + 2.f) * SR_IMMEDIATE_GUI_NS::GetDpiScale();

        /// Ключи берутся только за маркеры: клик по самой полосе оставлен для добавления
        if (mouse.y < m_barBottom) {
            return nearest;
        }

        for (uint64_t i = 0; i < gradient.keys.size(); ++i) {
            const float_t distance = SR_ABS(ToScreenX(gradient.keys[i].time) - mouse.x);
            if (distance <= nearestDistance) {
                nearestDistance = distance;
                nearest = static_cast<int32_t>(i);
            }
        }

        return nearest;
    }

    float_t ParticleGradientEditor::ToTime(float_t screenX) const {
        return (screenX - m_min.x) / SR_MAX(m_max.x - m_min.x, 1.f);
    }

    float_t ParticleGradientEditor::ToScreenX(float_t time) const {
        return m_min.x + time * (m_max.x - m_min.x);
    }
}

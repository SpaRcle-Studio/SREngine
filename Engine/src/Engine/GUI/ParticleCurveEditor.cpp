//
// Created by Monika on 30.11.2026.
//

#include <Engine/GUI/ParticleCurveEditor.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

#include <Utils/Common/StringFormat.h>

namespace SR_CORE_GUI_NS {
    static constexpr float_t ParticleKeyRadius = 4.f;
    static constexpr float_t ParticleKeyPickRadius = 7.f;
    static constexpr uint32_t ParticleAreaSamples = 48;

    static uint32_t ParticleCurveColor(float_t r, float_t g, float_t b, float_t a) {
        return SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(r, g, b, a));
    }

    ParticleEditResult ParticleCurveEditor::Draw(const char* id, SR_GRAPH_NS::ParticleCurve& first, SR_GRAPH_NS::ParticleCurve* pSecond,
        const SR_MATH_NS::FVector2& size, const BeforeChangeFn& onBeforeChange
    ) {
        ParticleEditResult result;

        SR_GRAPH_NS::ParticleCurve* curves[2] = { &first, pSecond };
        const uint32_t curvesCount = pSecond ? 2 : 1;

        SR_IMMEDIATE_GUI_NS::PushID(id);

        m_min = SR_IMMEDIATE_GUI_NS::GetCursorScreenPos();
        m_max = SR_MATH_NS::FVector2(m_min.x + size.x, m_min.y + size.y);

        SR_IMMEDIATE_GUI_NS::InvisibleButton("##CurveArea", size);
        const bool isHovered = SR_IMMEDIATE_GUI_NS::IsItemHovered();
        const SR_MATH_NS::FVector2 mouse = SR_IMMEDIATE_GUI_NS::GetMousePos();

        /// Диапазон замирает на время перетаскивания: иначе ключ уезжает из-под курсора вместе с осью
        if (!m_dragKey.IsValid()) {
            UpdateRange(first, pSecond);
        }

        if (isHovered && SR_IMMEDIATE_GUI_NS::IsMouseReleased(SR_IMMEDIATE_GUI_NS::MouseButton::Right)) {
            m_contextKey = FindKey(curves, curvesCount, mouse);
            m_contextCurve = m_contextKey.IsValid() ? m_contextKey.curve : FindNearestCurve(curves, curvesCount, mouse);
        }

        if (m_contextCurve >= static_cast<int32_t>(curvesCount)) {
            m_contextCurve = 0;
            m_contextKey = KeyRef();
        }

        if (SR_IMMEDIATE_GUI_NS::BeginPopupContextItem("##CurveContext")) {
            const auto menuResult = DrawContextMenu(curves, onBeforeChange);
            result.isChanged |= menuResult.isChanged;
            SR_IMMEDIATE_GUI_NS::EndPopup();
        }

        const bool isMouseDown = SR_IMMEDIATE_GUI_NS::IsMouseDown(SR_IMMEDIATE_GUI_NS::MouseButton::Left);
        const bool isPressed = isHovered && isMouseDown && !m_wasMouseDown;
        m_wasMouseDown = isMouseDown;

        const KeyRef hoveredKey = isHovered ? FindKey(curves, curvesCount, mouse) : KeyRef();

        if (isPressed) {
            m_dragKey = hoveredKey;
        }

        if (!isMouseDown) {
            m_dragKey = KeyRef();
        }

        if (m_dragKey.IsValid() && m_dragKey.curve < static_cast<int32_t>(curvesCount)) {
            auto&& keys = curves[m_dragKey.curve]->keys;
            const auto index = static_cast<uint64_t>(m_dragKey.key);

            if (index < keys.size()) {
                const SR_MATH_NS::FVector2 point = ToCurve(mouse);

                /// Соседи ограничивают время: ключи остаются отсортированными
                const float_t minTime = index > 0 ? keys[index - 1].time : 0.f;
                const float_t maxTime = index + 1 < keys.size() ? keys[index + 1].time : 1.f;
                const float_t time = SR_CLAMP(point.x, minTime, maxTime);

                if (!SR_EQUALS(time, keys[index].time) || !SR_EQUALS(point.y, keys[index].value)) {
                    if (onBeforeChange) {
                        onBeforeChange(true);
                    }
                    keys[index].time = time;
                    keys[index].value = point.y;
                    result.isChanged = true;
                    result.isDrag = true;
                }
            }
        }

        if (isHovered && !hoveredKey.IsValid() && SR_IMMEDIATE_GUI_NS::IsMouseDoubleClicked(SR_IMMEDIATE_GUI_NS::MouseButton::Left)) {
            const SR_MATH_NS::FVector2 point = ToCurve(mouse);
            const int32_t curveIndex = FindNearestCurve(curves, curvesCount, mouse);

            if (onBeforeChange) {
                onBeforeChange(false);
            }
            InsertKey(*curves[curveIndex], SR_CLAMP(point.x, 0.f, 1.f), point.y);
            result.isChanged = true;
        }

        DrawCurves(SR_IMMEDIATE_GUI_NS::GetWindowDrawList(), curves, curvesCount, m_dragKey.IsValid() ? m_dragKey : hoveredKey);

        SR_IMMEDIATE_GUI_NS::PopID();

        return result;
    }

    void ParticleCurveEditor::UpdateRange(const SR_GRAPH_NS::ParticleCurve& first, const SR_GRAPH_NS::ParticleCurve* pSecond) {
        float_t minimum = 0.f;
        float_t maximum = 0.f;

        for (auto&& key : first.keys) {
            minimum = SR_MIN(minimum, key.value);
            maximum = SR_MAX(maximum, key.value);
        }

        if (pSecond) {
            for (auto&& key : pSecond->keys) {
                minimum = SR_MIN(minimum, key.value);
                maximum = SR_MAX(maximum, key.value);
            }
        }

        if (maximum - minimum < 0.0001f) {
            maximum = minimum + 1.f;
        }

        const float_t padding = (maximum - minimum) * 0.1f;
        m_minValue = minimum - (minimum < 0.f ? padding : 0.f);
        m_maxValue = maximum + padding;
    }

    SR_MATH_NS::FVector2 ParticleCurveEditor::ToScreen(float_t time, float_t value) const {
        const float_t height = m_max.y - m_min.y;
        const float_t normalized = (value - m_minValue) / SR_MAX(m_maxValue - m_minValue, 0.0001f);
        const float_t y = SR_CLAMP(m_max.y - normalized * height, m_min.y, m_max.y);
        return SR_MATH_NS::FVector2(m_min.x + time * (m_max.x - m_min.x), y);
    }

    SR_MATH_NS::FVector2 ParticleCurveEditor::ToCurve(const SR_MATH_NS::FVector2& screen) const {
        const float_t width = SR_MAX(m_max.x - m_min.x, 1.f);
        const float_t height = SR_MAX(m_max.y - m_min.y, 1.f);
        const float_t time = (screen.x - m_min.x) / width;
        const float_t value = m_minValue + (m_max.y - screen.y) / height * (m_maxValue - m_minValue);
        return SR_MATH_NS::FVector2(time, value);
    }

    ParticleCurveEditor::KeyRef ParticleCurveEditor::FindKey(SR_GRAPH_NS::ParticleCurve* const* pCurves, uint32_t curvesCount, const SR_MATH_NS::FVector2& mouse) const {
        KeyRef nearest;
        const float_t pickRadius = ParticleKeyPickRadius * SR_IMMEDIATE_GUI_NS::GetDpiScale();
        float_t nearestDistance = pickRadius * pickRadius;

        for (uint32_t curve = 0; curve < curvesCount; ++curve) {
            auto&& keys = pCurves[curve]->keys;
            for (uint64_t i = 0; i < keys.size(); ++i) {
                const SR_MATH_NS::FVector2 point = ToScreen(keys[i].time, keys[i].value);
                const float_t dx = point.x - mouse.x;
                const float_t dy = point.y - mouse.y;
                const float_t distance = dx * dx + dy * dy;

                if (distance <= nearestDistance) {
                    nearestDistance = distance;
                    nearest.curve = static_cast<int32_t>(curve);
                    nearest.key = static_cast<int32_t>(i);
                }
            }
        }

        return nearest;
    }

    int32_t ParticleCurveEditor::FindNearestCurve(SR_GRAPH_NS::ParticleCurve* const* pCurves, uint32_t curvesCount, const SR_MATH_NS::FVector2& mouse) const {
        const float_t time = SR_CLAMP(ToCurve(mouse).x, 0.f, 1.f);

        int32_t nearest = 0;
        float_t nearestDistance = SR_FLOAT_MAX;

        for (uint32_t curve = 0; curve < curvesCount; ++curve) {
            const float_t distance = SR_ABS(ToScreen(time, pCurves[curve]->Evaluate(time)).y - mouse.y);
            if (distance < nearestDistance) {
                nearestDistance = distance;
                nearest = static_cast<int32_t>(curve);
            }
        }

        return nearest;
    }

    void ParticleCurveEditor::DrawCurves(void* pDrawList, SR_GRAPH_NS::ParticleCurve* const* pCurves, uint32_t curvesCount, const KeyRef& hoveredKey) {
        SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, m_min, m_max, ParticleCurveColor(0.12f, 0.12f, 0.14f, 1.f), 3.f);

        const float_t width = m_max.x - m_min.x;
        for (uint32_t i = 1; i < 4; ++i) {
            const float_t x = m_min.x + width * static_cast<float_t>(i) * 0.25f;
            SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, SR_MATH_NS::FVector2(x, m_min.y), SR_MATH_NS::FVector2(x, m_max.y), ParticleCurveColor(1.f, 1.f, 1.f, 0.06f));
        }

        if (m_minValue < 0.f && m_maxValue > 0.f) {
            const float_t zeroY = ToScreen(0.f, 0.f).y;
            SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, SR_MATH_NS::FVector2(m_min.x, zeroY), SR_MATH_NS::FVector2(m_max.x, zeroY), ParticleCurveColor(1.f, 1.f, 1.f, 0.2f));
        }

        if (curvesCount > 1) {
            const float_t step = 1.f / static_cast<float_t>(ParticleAreaSamples);
            for (uint32_t i = 0; i < ParticleAreaSamples; ++i) {
                const float_t time = (static_cast<float_t>(i) + 0.5f) * step;
                const float_t firstY = ToScreen(time, pCurves[0]->Evaluate(time)).y;
                const float_t secondY = ToScreen(time, pCurves[1]->Evaluate(time)).y;
                const float_t left = m_min.x + width * static_cast<float_t>(i) * step;

                SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList,
                    SR_MATH_NS::FVector2(left, SR_MIN(firstY, secondY)),
                    SR_MATH_NS::FVector2(left + width * step, SR_MAX(firstY, secondY)),
                    ParticleCurveColor(0.9f, 0.45f, 0.35f, 0.18f)
                );
            }
        }

        for (uint32_t curve = 0; curve < curvesCount; ++curve) {
            auto&& keys = pCurves[curve]->keys;
            const uint32_t lineColor = curve == 0 ? ParticleCurveColor(0.95f, 0.5f, 0.35f, 1.f) : ParticleCurveColor(0.4f, 0.7f, 1.f, 1.f);

            if (keys.empty()) {
                SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, ToScreen(0.f, 0.f), ToScreen(1.f, 0.f), lineColor, 2.f);
                continue;
            }

            /// До первого и после последнего ключа кривая постоянна (ParticleCurve::Evaluate)
            SR_MATH_NS::FVector2 previous = ToScreen(0.f, keys.front().value);
            for (uint64_t i = 0; i < keys.size(); ++i) {
                /// Гладкий участок между ключами рисуется ломаной по значениям кривой
                if (pCurves[curve]->smooth && i > 0) {
                    static constexpr uint32_t smoothSegments = 16;
                    const float_t from = keys[i - 1].time;
                    const float_t to = keys[i].time;

                    for (uint32_t segment = 1; segment < smoothSegments; ++segment) {
                        const float_t time = from + (to - from) * static_cast<float_t>(segment) / static_cast<float_t>(smoothSegments);
                        const SR_MATH_NS::FVector2 point = ToScreen(time, pCurves[curve]->Evaluate(time));
                        SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, previous, point, lineColor, 2.f);
                        previous = point;
                    }
                }

                const SR_MATH_NS::FVector2 point = ToScreen(keys[i].time, keys[i].value);
                SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, previous, point, lineColor, 2.f);
                previous = point;
            }
            SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, previous, ToScreen(1.f, keys.back().value), lineColor, 2.f);

            for (uint64_t i = 0; i < keys.size(); ++i) {
                const bool isHovered = hoveredKey.curve == static_cast<int32_t>(curve) && hoveredKey.key == static_cast<int32_t>(i);
                const SR_MATH_NS::FVector2 point = ToScreen(keys[i].time, keys[i].value);
                SR_IMMEDIATE_GUI_NS::DrawListAddCircleFilled(pDrawList, point, (isHovered ? ParticleKeyRadius + 1.5f : ParticleKeyRadius) * SR_IMMEDIATE_GUI_NS::GetDpiScale(),
                    isHovered ? ParticleCurveColor(1.f, 0.9f, 0.3f, 1.f) : ParticleCurveColor(0.95f, 0.95f, 0.95f, 1.f));
            }
        }

        if (hoveredKey.IsValid() && hoveredKey.curve < static_cast<int32_t>(curvesCount)) {
            auto&& keys = pCurves[hoveredKey.curve]->keys;
            if (static_cast<uint64_t>(hoveredKey.key) < keys.size()) {
                auto&& key = keys[hoveredKey.key];
                m_label.clear();
                SR_UTILS_NS::FormatTo(m_label, "{:.2f}: {:.3f}", key.time, key.value);
                SR_IMMEDIATE_GUI_NS::AddText(pDrawList, SR_MATH_NS::FVector2(m_min.x + 4.f, m_max.y - SR_IMMEDIATE_GUI_NS::GetFontSize() - 2.f),
                    ParticleCurveColor(1.f, 0.9f, 0.3f, 1.f), m_label.c_str());
            }
        }

        m_label.clear();
        SR_UTILS_NS::FormatTo(m_label, "{:.2f}", m_maxValue);
        SR_IMMEDIATE_GUI_NS::AddText(pDrawList, SR_MATH_NS::FVector2(m_min.x + 4.f * SR_IMMEDIATE_GUI_NS::GetDpiScale(), m_min.y + 2.f * SR_IMMEDIATE_GUI_NS::GetDpiScale()), ParticleCurveColor(1.f, 1.f, 1.f, 0.45f), m_label.c_str());

        SR_IMMEDIATE_GUI_NS::DrawListAddRect(pDrawList, m_min, m_max, ParticleCurveColor(1.f, 1.f, 1.f, 0.15f), 3.f);
    }

    ParticleEditResult ParticleCurveEditor::DrawContextMenu(SR_GRAPH_NS::ParticleCurve* const* pCurves, const BeforeChangeFn& onBeforeChange) {
        ParticleEditResult result;

        auto&& curve = *pCurves[m_contextCurve];

        const bool canDelete = m_contextKey.IsValid() && static_cast<uint64_t>(m_contextKey.key) < curve.keys.size();
        SR_IMMEDIATE_GUI_NS::BeginDisabled(!canDelete);
        if (SR_IMMEDIATE_GUI_NS::MenuItem("Delete key")) {
            if (onBeforeChange) {
                onBeforeChange(false);
            }
            curve.keys.erase(curve.keys.begin() + m_contextKey.key);
            m_contextKey = KeyRef();
            result.isChanged = true;
        }
        SR_IMMEDIATE_GUI_NS::EndDisabled();

        if (SR_IMMEDIATE_GUI_NS::MenuItem("Smooth", nullptr, curve.smooth)) {
            if (onBeforeChange) {
                onBeforeChange(false);
            }
            curve.smooth = !curve.smooth;
            result.isChanged = true;
        }

        SR_IMMEDIATE_GUI_NS::Separator();

        static constexpr std::array<const char*, 6> shapeNames = { "Constant", "Linear up", "Linear down", "Ease in", "Ease out", "Bell" };
        for (uint64_t i = 0; i < shapeNames.size(); ++i) {
            if (SR_IMMEDIATE_GUI_NS::MenuItem(shapeNames[i])) {
                if (onBeforeChange) {
                    onBeforeChange(false);
                }
                ApplyShape(curve, static_cast<CurveShape>(i));
                result.isChanged = true;
            }
        }

        return result;
    }

    void ParticleCurveEditor::ApplyShape(SR_GRAPH_NS::ParticleCurve& curve, CurveShape shape) {
        /// Форма строится в прежнем диапазоне значений кривой, чтобы не сбивать подобранный масштаб
        float_t low = 0.f;
        float_t high = 1.f;
        if (!curve.keys.empty()) {
            low = curve.keys.front().value;
            high = curve.keys.front().value;
            for (auto&& key : curve.keys) {
                low = SR_MIN(low, key.value);
                high = SR_MAX(high, key.value);
            }
            if (high - low < 0.0001f) {
                low = SR_MIN(low, 0.f);
                high = SR_MAX(high, low + 1.f);
            }
        }

        static constexpr uint32_t samples = 5;

        curve.keys.clear();

        for (uint32_t i = 0; i < samples; ++i) {
            const float_t t = static_cast<float_t>(i) / static_cast<float_t>(samples - 1);

            float_t factor = 0.f;
            switch (shape) {
                case CurveShape::Constant:
                    factor = 1.f;
                    break;
                case CurveShape::LinearUp:
                    factor = t;
                    break;
                case CurveShape::LinearDown:
                    factor = 1.f - t;
                    break;
                case CurveShape::EaseIn:
                    factor = t * t;
                    break;
                case CurveShape::EaseOut:
                    factor = 1.f - (1.f - t) * (1.f - t);
                    break;
                case CurveShape::Bell:
                    factor = std::sin(t * static_cast<float_t>(SR_PI));
                    break;
            }

            /// Прямые формы задаются двумя ключами, лишние точки только мешают править
            const bool isLinear = shape == CurveShape::Constant || shape == CurveShape::LinearUp || shape == CurveShape::LinearDown;
            if (isLinear && i != 0 && i != samples - 1) {
                continue;
            }

            curve.keys.emplace_back(t, low + (high - low) * factor);
        }
    }

    void ParticleCurveEditor::InsertKey(SR_GRAPH_NS::ParticleCurve& curve, float_t time, float_t value) {
        uint64_t index = 0;
        while (index < curve.keys.size() && curve.keys[index].time <= time) {
            ++index;
        }
        curve.keys.insert(curve.keys.begin() + index, SR_GRAPH_NS::ParticleCurveKey(time, value));
    }
}

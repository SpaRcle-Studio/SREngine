//
// Created by Monika on 12.12.2026.
//

#include <Engine/GUI/AnimationEditor/AnimationCurveView.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

#include <Utils/Common/StringFormat.h>

namespace SR_CORE_GUI_NS {
    static constexpr float_t AnimationCurveKeyRadius = 4.f;
    static constexpr float_t AnimationCurvePickRadius = 7.f;
    static constexpr float_t AnimationCurveHandleLength = 45.f;
    static constexpr float_t AnimationCurveSampleStep = 3.f;

    static uint32_t AnimationCurveColor(float_t r, float_t g, float_t b, float_t a) {
        return SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(r, g, b, a));
    }

    static float_t AnimationCurveDistanceSquared(const SR_MATH_NS::FVector2& a, const SR_MATH_NS::FVector2& b) {
        const float_t dx = a.x - b.x;
        const float_t dy = a.y - b.y;
        return dx * dx + dy * dy;
    }

    float_t AnimationCurveView::ToY(float_t value) const noexcept {
        const float_t normalized = (value - m_minValue) / SR_MAX(m_maxValue - m_minValue, 0.0001f);
        return m_bottom - normalized * (m_bottom - m_top);
    }

    float_t AnimationCurveView::ToValue(float_t y) const noexcept {
        return m_minValue + (m_bottom - y) / SR_MAX(m_bottom - m_top, 1.f) * (m_maxValue - m_minValue);
    }

    void AnimationCurveView::UpdateRange(const SR_ANIMATIONS_NS::AnimationCurve& curve, const AnimationTimeAxis& axis) {
        if (curve.keys.empty()) {
            m_minValue = 0.f;
            m_maxValue = 1.f;
            return;
        }

        float_t minimum = SR_FLOAT_MAX;
        float_t maximum = -SR_FLOAT_MAX;

        uint32_t hint = 0;
        for (float_t x = axis.left; x <= axis.right; x += AnimationCurveSampleStep * 4.f) {
            const float_t value = curve.Evaluate(axis.ToTime(x), hint);
            minimum = SR_MIN(minimum, value);
            maximum = SR_MAX(maximum, value);
        }

        for (auto&& key : curve.keys) {
            minimum = SR_MIN(minimum, key.value);
            maximum = SR_MAX(maximum, key.value);
        }

        if (maximum - minimum < 0.0001f) {
            minimum -= 0.5f;
            maximum += 0.5f;
        }

        const float_t padding = (maximum - minimum) * 0.1f;
        m_minValue = minimum - padding;
        m_maxValue = maximum + padding;
    }

    SR_MATH_NS::FVector2 AnimationCurveView::GetHandle(const AnimationTimeAxis& axis, const SR_ANIMATIONS_NS::AnimationCurveKey& key, bool isOut) const {
        const float_t pixelsPerSecond = (axis.right - axis.left) / SR_MAX(axis.end - axis.start, 0.0001f);
        const float_t pixelsPerValue = (m_bottom - m_top) / SR_MAX(m_maxValue - m_minValue, 0.0001f);
        const float_t tangent = isOut ? key.outTangent : key.inTangent;

        SR_MATH_NS::FVector2 direction(pixelsPerSecond, -tangent * pixelsPerValue);
        const float_t length = std::sqrt(direction.x * direction.x + direction.y * direction.y);
        if (length > 0.f) {
            direction.x /= length;
            direction.y /= length;
        }

        const float_t sign = isOut ? 1.f : -1.f;
        const float_t handleLength = AnimationCurveHandleLength * SR_IMMEDIATE_GUI_NS::GetDpiScale();
        return SR_MATH_NS::FVector2(axis.ToX(key.time) + direction.x * handleLength * sign, ToY(key.value) + direction.y * handleLength * sign);
    }

    AnimationEditResult AnimationCurveView::Draw(SR_ANIMATIONS_NS::AnimationClipData& clip, const AnimationTrackRef& track, const AnimationTimeAxis& axis,
        AnimationEditorSelection& selection, float_t snap, float_t height, const ChangeCallback& onBeforeChange
    ) {
        AnimationEditResult result;

        if (track.type != AnimationTrackType::Property || !AnimationTrackModel::IsValid(clip, track)) {
            return result;
        }

        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();
        const float_t pickRadius = AnimationCurvePickRadius * dpiScale;

        auto&& keys = clip.GetPropertyCurvesMutable()[track.index].curve.keys;

        SR_IMMEDIATE_GUI_NS::PushID("AnimationCurve");

        const SR_MATH_NS::FVector2 origin = SR_IMMEDIATE_GUI_NS::GetCursorScreenPos();
        m_top = origin.y + 4.f * dpiScale;
        m_bottom = origin.y + height - 4.f * dpiScale;

        SR_IMMEDIATE_GUI_NS::SetCursorScreenPos(SR_MATH_NS::FVector2(axis.left, origin.y));
        SR_IMMEDIATE_GUI_NS::InvisibleButton("##CurveArea", SR_MATH_NS::FVector2(SR_MAX(axis.right - axis.left, 1.f), height));
        const bool isHovered = SR_IMMEDIATE_GUI_NS::IsItemHovered();
        const SR_MATH_NS::FVector2 mouse = SR_IMMEDIATE_GUI_NS::GetMousePos();

        /// во время перетаскивания шкала значений стоит: иначе ключ уезжает из-под курсора вместе с ней
        if (m_drag == DragTarget::None) {
            UpdateRange(clip.GetPropertyCurves()[track.index].curve, axis);
        }

        const bool isSelectedHere = selection.HasKey() && selection.track == track && selection.key < keys.size();

        uint32_t hoveredKey = SR_ID_INVALID;
        DragTarget hoveredHandle = DragTarget::None;
        if (isHovered) {
            float_t nearest = pickRadius * pickRadius;
            for (uint32_t i = 0; i < keys.size(); ++i) {
                const float_t distance = AnimationCurveDistanceSquared(mouse, SR_MATH_NS::FVector2(axis.ToX(keys[i].time), ToY(keys[i].value)));
                if (distance <= nearest) {
                    nearest = distance;
                    hoveredKey = i;
                }
            }

            if (isSelectedHere && keys[selection.key].interpolation == SR_ANIMATIONS_NS::AnimationInterpolation::Cubic) {
                if (AnimationCurveDistanceSquared(mouse, GetHandle(axis, keys[selection.key], true)) <= pickRadius * pickRadius) {
                    hoveredHandle = DragTarget::OutTangent;
                }
                else if (AnimationCurveDistanceSquared(mouse, GetHandle(axis, keys[selection.key], false)) <= pickRadius * pickRadius) {
                    hoveredHandle = DragTarget::InTangent;
                }
            }
        }

        if (SR_IMMEDIATE_GUI_NS::IsItemClicked(SR_IMMEDIATE_GUI_NS::MouseButton::Left)) {
            if (hoveredHandle != DragTarget::None) {
                m_drag = hoveredHandle;
            }
            else if (hoveredKey != SR_ID_INVALID) {
                selection.Select(track, hoveredKey);
                m_drag = DragTarget::Key;
            }
        }

        if (isHovered && hoveredKey == SR_ID_INVALID && hoveredHandle == DragTarget::None && SR_IMMEDIATE_GUI_NS::IsMouseDoubleClicked(SR_IMMEDIATE_GUI_NS::MouseButton::Left)) {
            onBeforeChange();
            const uint32_t key = AnimationTrackModel::AddKey(clip, track, AnimationTimelineView::Snap(axis.ToTime(mouse.x), snap));
            if (key < keys.size()) {
                keys[key].value = ToValue(mouse.y);
            }
            selection.Select(track, key);
            result.isChanged = true;
        }

        if (m_drag != DragTarget::None) {
            const bool isValid = selection.HasKey() && selection.track == track && selection.key < keys.size();
            if (!SR_IMMEDIATE_GUI_NS::IsMouseDown(SR_IMMEDIATE_GUI_NS::MouseButton::Left) || !isValid) {
                m_drag = DragTarget::None;
            }
            else if (m_drag == DragTarget::Key) {
                const float_t time = AnimationTimelineView::Snap(axis.ToTime(mouse.x), snap);
                const float_t value = ToValue(mouse.y);

                auto&& key = keys[selection.key];
                if (!SR_EQUALS(time, key.time) || !SR_EQUALS(value, key.value)) {
                    onBeforeChange();
                    selection.key = AnimationTrackModel::SetKeyTime(clip, track, selection.key, time);
                    keys[selection.key].value = value;
                    result.isChanged = true;
                }
            }
            else {
                auto&& key = keys[selection.key];
                const float_t keyX = axis.ToX(key.time);
                const float_t keyY = ToY(key.value);
                const bool isOut = m_drag == DragTarget::OutTangent;

                /// ручка не переходит на другую сторону ключа: тангент вертикали не определён
                float_t dx = mouse.x - keyX;
                dx = isOut ? SR_MAX(dx, 1.f) : SR_MIN(dx, -1.f);

                const float_t pixelsPerSecond = (axis.right - axis.left) / SR_MAX(axis.end - axis.start, 0.0001f);
                const float_t pixelsPerValue = (m_bottom - m_top) / SR_MAX(m_maxValue - m_minValue, 0.0001f);
                const float_t tangent = -((mouse.y - keyY) / pixelsPerValue) / (dx / pixelsPerSecond);

                float_t& target = isOut ? key.outTangent : key.inTangent;
                if (!SR_EQUALS(target, tangent)) {
                    onBeforeChange();
                    target = tangent;
                    result.isChanged = true;
                }
            }
        }

        auto&& pDrawList = SR_IMMEDIATE_GUI_NS::GetWindowDrawList();
        const SR_MATH_NS::FVector2 areaMin(axis.left, m_top - 4.f * dpiScale);
        const SR_MATH_NS::FVector2 areaMax(axis.right, m_bottom + 4.f * dpiScale);
        SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, areaMin, areaMax, AnimationCurveColor(0.11f, 0.11f, 0.13f, 1.f));

        if (m_minValue < 0.f && m_maxValue > 0.f) {
            SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, SR_MATH_NS::FVector2(axis.left, ToY(0.f)), SR_MATH_NS::FVector2(axis.right, ToY(0.f)), AnimationCurveColor(1.f, 1.f, 1.f, 0.15f));
        }

        if (!keys.empty()) {
            auto&& curve = clip.GetPropertyCurves()[track.index].curve;
            uint32_t hint = 0;
            SR_MATH_NS::FVector2 previous(axis.left, ToY(curve.Evaluate(axis.ToTime(axis.left), hint)));
            for (float_t x = axis.left + AnimationCurveSampleStep; x <= axis.right; x += AnimationCurveSampleStep) {
                const SR_MATH_NS::FVector2 point(x, ToY(curve.Evaluate(axis.ToTime(x), hint)));
                SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, previous, point, AnimationCurveColor(0.55f, 0.75f, 1.f, 1.f), 2.f);
                previous = point;
            }
        }

        for (uint32_t i = 0; i < keys.size(); ++i) {
            const SR_MATH_NS::FVector2 point(axis.ToX(keys[i].time), ToY(keys[i].value));
            const bool isSelected = isSelectedHere && selection.key == i;
            const bool isKeyHovered = hoveredKey == i;
            SR_IMMEDIATE_GUI_NS::DrawListAddCircleFilled(pDrawList, point, isSelected || isKeyHovered ? (AnimationCurveKeyRadius + 1.5f) * dpiScale : AnimationCurveKeyRadius * dpiScale,
                isSelected ? AnimationCurveColor(1.f, 0.9f, 0.3f, 1.f) : AnimationCurveColor(0.95f, 0.95f, 0.95f, 1.f));
        }

        if (isSelectedHere && keys[selection.key].interpolation == SR_ANIMATIONS_NS::AnimationInterpolation::Cubic) {
            auto&& key = keys[selection.key];
            const SR_MATH_NS::FVector2 point(axis.ToX(key.time), ToY(key.value));
            for (const bool isOut : { false, true }) {
                const SR_MATH_NS::FVector2 handle = GetHandle(axis, key, isOut);
                const bool isActive = m_drag == (isOut ? DragTarget::OutTangent : DragTarget::InTangent) || hoveredHandle == (isOut ? DragTarget::OutTangent : DragTarget::InTangent);
                SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, point, handle, AnimationCurveColor(1.f, 1.f, 1.f, 0.5f));
                SR_IMMEDIATE_GUI_NS::DrawListAddCircleFilled(pDrawList, handle, (isActive ? 4.5f : 3.5f) * dpiScale, AnimationCurveColor(0.9f, 0.6f, 0.3f, 1.f));
            }
        }

        m_label.clear();
        SR_UTILS_NS::FormatTo(m_label, "{:.3f}", m_maxValue);
        SR_IMMEDIATE_GUI_NS::AddText(pDrawList, SR_MATH_NS::FVector2(axis.left + 4.f * dpiScale, m_top), AnimationCurveColor(1.f, 1.f, 1.f, 0.45f), m_label.c_str());
        m_label.clear();
        SR_UTILS_NS::FormatTo(m_label, "{:.3f}", m_minValue);
        SR_IMMEDIATE_GUI_NS::AddText(pDrawList, SR_MATH_NS::FVector2(axis.left + 4.f * dpiScale, m_bottom - SR_IMMEDIATE_GUI_NS::GetFontSize()), AnimationCurveColor(1.f, 1.f, 1.f, 0.45f), m_label.c_str());

        SR_IMMEDIATE_GUI_NS::PopID();

        return result;
    }
}

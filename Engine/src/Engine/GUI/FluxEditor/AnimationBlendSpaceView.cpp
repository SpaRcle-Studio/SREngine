//
// Created by Monika on 04.12.2026.
//

#include <Engine/GUI/FluxEditor/AnimationBlendSpaceView.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

namespace SR_CORE_GUI_NS {
    AnimationBlendSpaceView::Bounds AnimationBlendSpaceView::ComputeBounds(const SR_UTILS_NS::Vector<SR_ANIMATIONS_NS::AnimationBlendSample>& samples, const bool is2D) {
        Bounds bounds;
        bounds.min = SR_MATH_NS::FVector2(SR_FLOAT_MAX, SR_FLOAT_MAX);
        bounds.max = SR_MATH_NS::FVector2(-SR_FLOAT_MAX, -SR_FLOAT_MAX);

        for (auto&& sample : samples) {
            bounds.min.x = SR_MIN(bounds.min.x, sample.position.x);
            bounds.min.y = SR_MIN(bounds.min.y, sample.position.y);
            bounds.max.x = SR_MAX(bounds.max.x, sample.position.x);
            bounds.max.y = SR_MAX(bounds.max.y, sample.position.y);
        }

        if (samples.empty()) {
            bounds.min = SR_MATH_NS::FVector2(0.f, 0.f);
            bounds.max = SR_MATH_NS::FVector2(1.f, 1.f);
        }

        if (!is2D) {
            bounds.min.y = -1.f;
            bounds.max.y = 1.f;
        }

        const float_t sizeX = bounds.max.x - bounds.min.x;
        const float_t paddingX = sizeX > SR_FLT_EPSILON ? sizeX * 0.1f : 1.f;
        bounds.min.x -= paddingX;
        bounds.max.x += paddingX;

        const float_t sizeY = bounds.max.y - bounds.min.y;
        const float_t paddingY = sizeY > SR_FLT_EPSILON ? sizeY * 0.1f : 1.f;
        bounds.min.y -= paddingY;
        bounds.max.y += paddingY;

        return bounds;
    }

    void AnimationBlendSpaceView::Draw(SR_ANIMATIONS_NS::AnimationBlendSpaceNode& node, const SR_ANIMATIONS_NS::AnimationBlendSpaceRuntime* pRuntime, const ChangeCallback& onBeforeChange) {
        auto&& samples = node.GetSamples();
        const bool is2D = dynamic_cast<SR_ANIMATIONS_NS::AnimationBlendSpace2DNode*>(&node) != nullptr;

        if (m_pDraggedNode != &node) {
            m_pDraggedNode = nullptr;
            m_draggedSample = SR_ID_INVALID;
        }

        const Bounds bounds = m_draggedSample != SR_ID_INVALID ? m_dragBounds : ComputeBounds(samples, is2D);

        const float_t dpiScale = SR_IMMEDIATE_GUI_NS::GetDpiScale();

        const float_t width = SR_MAX(SR_IMMEDIATE_GUI_NS::GetContentRegionAvail().x, 100.f * dpiScale);
        const float_t height = is2D ? width * 0.75f : 64.f * dpiScale;
        const SR_MATH_NS::FVector2 origin = SR_IMMEDIATE_GUI_NS::GetCursorScreenPos();
        const SR_MATH_NS::FVector2 size(width, height);

        SR_IMMEDIATE_GUI_NS::InvisibleButton("##BlendSpaceCanvas", size);
        const bool isHovered = SR_IMMEDIATE_GUI_NS::IsItemHovered();

        auto&& toScreen = [&](const SR_MATH_NS::FVector2& position) {
            const float_t u = (position.x - bounds.min.x) / (bounds.max.x - bounds.min.x);
            const float_t v = is2D ? (position.y - bounds.min.y) / (bounds.max.y - bounds.min.y) : 0.5f;
            return SR_MATH_NS::FVector2(origin.x + u * size.x, origin.y + (1.f - v) * size.y);
        };

        auto&& toSpace = [&](const SR_MATH_NS::FVector2& screen) {
            const float_t u = (screen.x - origin.x) / size.x;
            const float_t v = 1.f - (screen.y - origin.y) / size.y;
            return SR_MATH_NS::FVector2(
                bounds.min.x + u * (bounds.max.x - bounds.min.x),
                is2D ? bounds.min.y + v * (bounds.max.y - bounds.min.y) : 0.f
            );
        };

        auto&& pDrawList = SR_IMMEDIATE_GUI_NS::GetWindowDrawList();
        const uint32_t background = SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(0.12f, 0.12f, 0.14f, 1.f));
        const uint32_t border = SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(0.35f, 0.35f, 0.4f, 1.f));
        const uint32_t pointColor = SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(0.85f, 0.85f, 0.9f, 1.f));
        const uint32_t activeColor = SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(1.f, 0.6f, 0.15f, 1.f));
        const uint32_t markerColor = SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(0.2f, 0.85f, 0.3f, 1.f));
        const uint32_t textColor = SR_IMMEDIATE_GUI_NS::GetColorU32(SR_IMMEDIATE_GUI_NS::StyleColor::Text);

        SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, origin, origin + size, background, 4.f * dpiScale);
        SR_IMMEDIATE_GUI_NS::DrawListAddRect(pDrawList, origin, origin + size, border, 4.f * dpiScale);

        if (!is2D) {
            SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, SR_MATH_NS::FVector2(origin.x, origin.y + size.y * 0.5f), SR_MATH_NS::FVector2(origin.x + size.x, origin.y + size.y * 0.5f), border);
        }

        const float_t pointRadius = 6.f * dpiScale;
        const SR_MATH_NS::FVector2 mouse = SR_IMMEDIATE_GUI_NS::GetMousePos();

        uint32_t hoveredSample = SR_ID_INVALID;
        SR_MATH_NS::FVector2 weightedPosition;
        float_t totalWeight = 0.f;

        static SR_UTILS_NS::String label;

        for (uint32_t i = 0; i < samples.size(); ++i) {
            auto&& sample = samples[i];
            const SR_MATH_NS::FVector2 point = toScreen(sample.position);

            const SR_MATH_NS::FVector2 delta = mouse - point;
            if (isHovered && delta.x * delta.x + delta.y * delta.y <= (pointRadius + 3.f * dpiScale) * (pointRadius + 3.f * dpiScale)) {
                hoveredSample = i;
            }

            const float_t weight = pRuntime && i < pRuntime->weights.size() ? pRuntime->weights[i] : 0.f;
            if (weight > 0.f) {
                weightedPosition = weightedPosition + sample.position * weight;
                totalWeight += weight;
            }

            const bool isActive = i == m_draggedSample || i == hoveredSample;
            SR_IMMEDIATE_GUI_NS::DrawListAddCircleFilled(pDrawList, point, pointRadius + weight * 4.f * dpiScale, isActive ? activeColor : pointColor);

            label.clear();
            const SR_UTILS_NS::Path clipPath = sample.clip.GetPath();
            if (clipPath.IsEmpty()) {
                label = "?";
            }
            else {
                SR_UTILS_NS::FormatTo(label, "{}", clipPath.GetBaseNameView());
            }

            if (weight > 0.f) {
                SR_UTILS_NS::FormatTo(label, " {:.2f}", weight);
            }
            SR_IMMEDIATE_GUI_NS::AddText(pDrawList, point + SR_MATH_NS::FVector2(pointRadius + 2.f * dpiScale, is2D ? -pointRadius - 12.f * dpiScale : 8.f * dpiScale), textColor, label.c_str());
        }

        if (totalWeight > 0.f) {
            const SR_MATH_NS::FVector2 marker = toScreen(weightedPosition / totalWeight);
            SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, marker - SR_MATH_NS::FVector2(0.f, 10.f * dpiScale), marker + SR_MATH_NS::FVector2(0.f, 10.f * dpiScale), markerColor, 2.f);
            if (is2D) {
                SR_IMMEDIATE_GUI_NS::DrawListAddLine(pDrawList, marker - SR_MATH_NS::FVector2(10.f * dpiScale, 0.f), marker + SR_MATH_NS::FVector2(10.f * dpiScale, 0.f), markerColor, 2.f);
            }
        }

        const bool isMouseDown = SR_IMMEDIATE_GUI_NS::IsMouseDown(SR_IMMEDIATE_GUI_NS::MouseButton::Left);

        if (m_draggedSample == SR_ID_INVALID && isMouseDown && hoveredSample != SR_ID_INVALID) {
            m_pDraggedNode = &node;
            m_draggedSample = hoveredSample;
            m_dragBounds = bounds;
            if (onBeforeChange) {
                onBeforeChange();
            }
        }

        if (m_draggedSample != SR_ID_INVALID) {
            if (!isMouseDown || m_draggedSample >= samples.size()) {
                m_pDraggedNode = nullptr;
                m_draggedSample = SR_ID_INVALID;
                /// порядок точек по X строится при создании рантайма
                node.MarkGraphDirty();
            }
            else {
                const SR_MATH_NS::FVector2 position = toSpace(mouse);
                auto&& sample = samples[m_draggedSample];
                sample.position.x = SR_CLAMP(position.x, bounds.min.x, bounds.max.x);
                if (is2D) {
                    sample.position.y = SR_CLAMP(position.y, bounds.min.y, bounds.max.y);
                }

                label.clear();
                SR_UTILS_NS::FormatTo(label, is2D ? "{:.2f}, {:.2f}" : "{:.2f}", sample.position.x, sample.position.y);
                SR_IMMEDIATE_GUI_NS::AddText(pDrawList, origin + SR_MATH_NS::FVector2(6.f, 4.f) * dpiScale, textColor, label.c_str());
            }
        }
    }
}

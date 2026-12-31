//
//  Created by Ilan Vinograd on 29.12.2026.
//

#include <Engine/GUI/SelectionBox.h>

#include <ImmediateGUI/GUI/ImmediateGUI.h>

namespace SR_CORE_GUI_NS {
    void SelectionBox::BeginSelection(const SR_MATH_NS::FVector2& mousePos) {
        if (!m_holding) {
            m_holding = true;
            m_cancelled = false;
            m_startPoint = m_endPoint = mousePos;
        }
    }

    void SelectionBox::UpdateSelection(const SR_MATH_NS::FVector2& mousePos) {
        if (m_holding) {
            m_endPoint = mousePos;
        }
    }

    void SelectionBox::Draw(const SR_MATH_NS::FVector2& imagePosition, const SR_MATH_NS::FVector2& textureSize) const {
        if (!IsDragged()) {
            return;
        }

        const SR_MATH_NS::FVector2 realStartPoint = CalculateRealPosition(m_startPoint, imagePosition, textureSize);
        const SR_MATH_NS::FVector2 realEndPoint = CalculateRealPosition(m_endPoint, imagePosition, textureSize);

        const auto backgroundColor = SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(0.2f, 0.5f, 1.f, 0.3f));
        const auto borderColor = SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(0.2f, 0.5f, 1.f, 1.f));

        auto&& pDrawList = SR_IMMEDIATE_GUI_NS::GetWindowDrawList();
        SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, realStartPoint, realEndPoint, backgroundColor);
        SR_IMMEDIATE_GUI_NS::DrawListAddRect(pDrawList, realStartPoint, realEndPoint, borderColor);
    }

    void SelectionBox::CancelSelection() {
        if (m_holding) {
            m_holding = false;
            m_cancelled = true;
        }
    }

    void SelectionBox::ResetSelection() {
        m_holding = false;
        m_cancelled = false;
    }

    bool SelectionBox::IsDragged() const {
        if (!m_holding) {
            return false;
        }

        constexpr float_t minDragDistance = 0.005f;
        const SR_MATH_NS::FVector2 distance = m_endPoint - m_startPoint;

        return SR_ABS(distance.x) > minDragDistance || SR_ABS(distance.y) > minDragDistance;
    }

    SR_MATH_NS::FVector2 SelectionBox::GetMin() const {
        SR_MATH_NS::FVector2 min;
        min.x = SR_CLAMP(SR_MIN(m_startPoint.x, m_endPoint.x), 0.f, 1.f);
        min.y = SR_CLAMP(SR_MIN(m_startPoint.y, m_endPoint.y), 0.f, 1.f);
        return min;
    }

    SR_MATH_NS::FVector2 SelectionBox::GetMax() const {
        SR_MATH_NS::FVector2 max;
        max.x = SR_CLAMP(SR_MAX(m_startPoint.x, m_endPoint.x), 0.f, 1.f);
        max.y = SR_CLAMP(SR_MAX(m_startPoint.y, m_endPoint.y), 0.f, 1.f);
        return max;
    }

    SR_MATH_NS::FVector2 SelectionBox::CalculateRealPosition(const SR_MATH_NS::FVector2& position, const SR_MATH_NS::FVector2& imagePosition, const SR_MATH_NS::FVector2& textureSize) const {
        return position * textureSize + imagePosition;
    }
}

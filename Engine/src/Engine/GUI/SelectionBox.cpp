//
//  Created by Ilan Vinograd on 29.12.2026.
//

#include <Engine/GUI/SelectionBox.h>
#include <ImmediateGUI/GUI/ImmediateGUI.h>

namespace SR_CORE_GUI_NS {

    void SelectionBox::BeginSelection(const SR_MATH_NS::FVector2& mousePos) {

        if (!m_holding) {
            m_holding = true;
            m_startPoint = m_endPoint = mousePos;
            SR_LOG("m_startPoint X: {} Y: {}", m_startPoint.x, m_startPoint.y);
        }
    }

    void SelectionBox::UpdateSelection(const SR_MATH_NS::FVector2& mousePos) {
        if (m_holding) {
            m_endPoint = mousePos;
            SR_LOG("m_endPoint X: {} Y: {}", m_endPoint.x, m_endPoint.y);
        }
    }

    void SelectionBox::Draw(const SR_MATH_NS::FVector2& imagePosition, const SR_MATH_NS::FVector2& textureSize) const {
        if (!m_holding) {
            return;
        }

        const SR_MATH_NS::FVector2 realStartPoint = CalculateRealPosition(m_startPoint, imagePosition, textureSize);
        const SR_MATH_NS::FVector2 realEndPoint = CalculateRealPosition(m_endPoint, imagePosition, textureSize);

        const auto bg = SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(0.2f, 0.5f, 1.f, 0.3f));
        const auto border = SR_IMMEDIATE_GUI_NS::ColorConvertFloat4ToU32(SR_MATH_NS::FVector4(0.2f, 0.5f, 1.f, 1.f));

        auto&& pDrawList = SR_IMMEDIATE_GUI_NS::GetWindowDrawList();
        SR_IMMEDIATE_GUI_NS::DrawListAddRectFilled(pDrawList, realStartPoint, realEndPoint, bg);
        SR_IMMEDIATE_GUI_NS::DrawListAddRect(pDrawList, realStartPoint, realEndPoint, border);
    }

    void SelectionBox::ResetSelection() {
        m_holding = false;
    }

    SR_MATH_NS::FVector2 SelectionBox::CalculateRealPosition(const SR_MATH_NS::FVector2& position, const SR_MATH_NS::FVector2& imagePosition, const SR_MATH_NS::FVector2& textureSize) const {
        return position * textureSize + imagePosition;
    }
}
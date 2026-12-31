//
//  Created by Ilan Vinograd on 29.12.2026.
//

#ifndef SR_ENGINE_SELECTION_BOX_H
#define SR_ENGINE_SELECTION_BOX_H

#include <Engine/stdInclude.h>

#include <Utils/Math/Vector2.h>
#include <Utils/Common/NonCopyable.h>

namespace SR_CORE_GUI_NS {
    class SelectionBox : public SR_UTILS_NS::NonCopyable {
    public:
        void BeginSelection(const SR_MATH_NS::FVector2& mousePos);
        void UpdateSelection(const SR_MATH_NS::FVector2& mousePos);
        void Draw(const SR_MATH_NS::FVector2& imagePosition, const SR_MATH_NS::FVector2& textureSize) const;
        void CancelSelection();
        void ResetSelection();

        SR_NODISCARD bool IsDragged() const;
        SR_NODISCARD bool IsCancelled() const { return m_cancelled; }
        SR_NODISCARD SR_MATH_NS::FVector2 GetMin() const;
        SR_NODISCARD SR_MATH_NS::FVector2 GetMax() const;

    private:
        SR_NODISCARD SR_MATH_NS::FVector2 CalculateRealPosition(const SR_MATH_NS::FVector2& position, const SR_MATH_NS::FVector2& imagePosition, const SR_MATH_NS::FVector2& textureSize) const;

    private:
        bool m_holding = false;
        bool m_cancelled = false;
        SR_MATH_NS::FVector2 m_startPoint;
        SR_MATH_NS::FVector2 m_endPoint;

    };
}

#endif //SR_ENGINE_SELECTION_BOX_H

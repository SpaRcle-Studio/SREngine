//
//  Created by Ilan Vinograd on 29.12.2026.
//

// BUG LIST TO FIX (IN THE END)
// - if hold RMB or wheel the selection box will bug.

#ifndef SR_ENGINE_SELECT_BOX_H
#define SR_ENGINE_SELECT_BOX_H

#include <Engine/stdInclude.h>

#include <Utils/Math/Vector2.h>

#include <Utils/Common/NonCopyable.h> 

namespace SR_CORE_GUI_NS {

    class SelectionBox : public SR_UTILS_NS::NonCopyable {
        public:
            void BeginSelection(const SR_MATH_NS::FVector2& mousePos);
            void UpdateSelection(const SR_MATH_NS::FVector2& mousePos);
            void Draw(const SR_MATH_NS::FVector2& imagePosition, const SR_MATH_NS::FVector2& textureSize) const;
            void ResetSelection();

        private:
            SR_MATH_NS::FVector2 CalculateRealPosition(const SR_MATH_NS::FVector2& position, const SR_MATH_NS::FVector2& imagePosition, const SR_MATH_NS::FVector2& textureSize) const;

            bool m_holding = false;
            SR_MATH_NS::FVector2 m_startPoint;
            SR_MATH_NS::FVector2 m_endPoint;
    };
}

#endif //SR_ENGINE_SELECT_BOX_H
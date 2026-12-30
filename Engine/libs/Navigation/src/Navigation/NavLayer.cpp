//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavLayer.h>

namespace SR_NAVIGATION_NS {
    void INavLayer::GetTileCoord(const SR_MATH_NS::FVector3& position, int32_t& tileX, int32_t& tileZ) const {
        const float_t tileSize = SR_MAX(GetTileSize(), 1e-3f);
        const SR_MATH_NS::FVector3 origin = GetTileOrigin();
        tileX = static_cast<int32_t>(std::floor((position.x - origin.x) / tileSize));
        tileZ = static_cast<int32_t>(std::floor((position.z - origin.z) / tileSize));
    }
}

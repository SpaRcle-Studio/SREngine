//
// Created by Monika on 01.12.2026.
//

#include <Engine/World/PhysicsParticleCollider.h>

#include <Physics/3D/Raycast3D.h>
#include <Physics/PhysicsWorld.h>

namespace SR_CORE_NS {
    bool PhysicsParticleCollider::Raycast(const SR_MATH_NS::FVector3& origin, const SR_MATH_NS::FVector3& direction, float_t distance,
        const SR_UTILS_NS::LayerMask& layerMask, SR_MATH_NS::FVector3& hitPosition, SR_MATH_NS::FVector3& hitNormal
    ) {
        std::lock_guard lock(m_mutex);

        auto&& raycast = SR_PHYSICS_NS::RayCast3D::Instance();
        auto&& pWorld = raycast.GetWorld();

        if (!pWorld || !pWorld->GetRayCast3DImpl()) {
            return false;
        }

        raycast.Cast(m_hits, origin, direction, distance, 1, layerMask);

        if (m_hits.empty()) {
            return false;
        }

        hitPosition = m_hits[0].position;
        hitNormal = m_hits[0].normal;

        return true;
    }
}

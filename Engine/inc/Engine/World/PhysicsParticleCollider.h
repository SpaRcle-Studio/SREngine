//
// Created by Monika on 01.12.2026.
//

#ifndef SR_ENGINE_WORLD_PHYSICS_PARTICLE_COLLIDER_H
#define SR_ENGINE_WORLD_PHYSICS_PARTICLE_COLLIDER_H

#include <Engine/stdInclude.h>

#include <Graphics/Particles/ParticleSimulation.h>

namespace SR_CORE_NS {
    /// Столкновения частиц (Collision в режиме World) с коллайдерами физики сцены через RayCast3D.
    class PhysicsParticleCollider final : public SR_GRAPH_NS::ParticleWorldCollider, public SR_UTILS_NS::NonCopyable {
    public:
        bool Raycast(const SR_MATH_NS::FVector3& origin, const SR_MATH_NS::FVector3& direction, float_t distance,
            const SR_UTILS_NS::LayerMask& layerMask, SR_MATH_NS::FVector3& hitPosition, SR_MATH_NS::FVector3& hitNormal) override;

    private:
        /// Запросы приходят из рабочих потоков частиц, а фильтр запроса трогает счётчики ссылок объектов сцены
        std::mutex m_mutex;
        SR_UTILS_NS::RayCastHits m_hits;

    };
}

#endif //SR_ENGINE_WORLD_PHYSICS_PARTICLE_COLLIDER_H

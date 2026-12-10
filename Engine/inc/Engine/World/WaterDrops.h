//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_DROPS_H
#define SR_ENGINE_WORLD_WATER_DROPS_H

#include <Engine/World/Terrain.h>
#include <Engine/World/WaterProjectiles.h>

#include <Graphics/Material/Material.h>

#include <Utils/Common/Vertices.h>
#include <Utils/ECS/GameObject.h>

namespace SR_CORE_NS {
    /// Летящие капли (WaterProjectiles) - шарами своего объёма ("Water Drop" под пулом чанков, материал мешей воды):
    /// шар вытянут по скорости капли и колышется
    class WaterDrops : public SR_UTILS_NS::NonCopyable {
    public:
        /// cellVolume - объём клетки сетки (м³): по нему масса капли - в объём
        void Update(Terrain& terrain, const SR_UTILS_NS::Path& material, SR_UTILS_NS::StringAtom layer,
            const SR_UTILS_NS::Vector<WaterProjectile>& projectiles, float_t cellVolume, float_t dt);
        void Destroy();

    private:
        struct Drop {
            uint64_t id = 0;
            SR_UTILS_NS::GameObject::Ptr object;
            float_t phase = 0.f;
        };

        SR_NODISCARD bool CreateObject(Terrain& terrain, SR_UTILS_NS::StringAtom layer, Drop& drop);
        void BuildSphere();
        void DestroyDrops();

    private:
        /// Один материал на все капли: Material::Load создаёт новый экземпляр, а без последней капли данные материала
        /// выгружались бы и загружались заново с каждой новой
        SR_UTILS_NS::Path m_materialPath;
        SR_GRAPH_NS::BaseMaterial::Ptr m_material;

        SR_UTILS_NS::Vector<Drop> m_drops;
        SR_UTILS_NS::Vector<Drop> m_next;
        SR_UTILS_NS::Vector<uint8_t> m_used;
        float_t m_time = 0.f;
        float_t m_nextPhase = 0.f;

        SR_UTILS_NS::VertexDataBuffer m_sphereVertices;
        SR_UTILS_NS::Vector<uint32_t> m_sphereIndices;

    };
}

#endif //SR_ENGINE_WORLD_WATER_DROPS_H

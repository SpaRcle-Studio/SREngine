//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_UNDERWATER_H
#define SR_ENGINE_WORLD_WATER_UNDERWATER_H

#include <Engine/World/Terrain.h>

#include <Utils/ECS/GameObject.h>

namespace SR_GTYPES_NS {
    class ProceduralMesh;
}

namespace SR_CORE_NS {
    /// Толща воды у камеры: объект "Water Volume" под пулом чанков - сфера вокруг камеры с материалом толщи
    /// (Water/water-underwater.srsl), включается, когда ближняя плоскость камеры может быть под водой
    class WaterUnderwater : public SR_UTILS_NS::NonCopyable {
    public:
        void Update(const Terrain& terrain, const SR_UTILS_NS::Path& material, SR_UTILS_NS::StringAtom layer, const SR_MATH_NS::FVector3& observer,
            bool isVolumeNeeded);
        void Destroy();

    private:
        void BuildMesh();

    private:
        SR_UTILS_NS::GameObject::Ptr m_object;
        SR_HTYPES_NS::Ref<SR_GTYPES_NS::ProceduralMesh> m_mesh;
        bool m_isEnabled = false;

    };
}

#endif //SR_ENGINE_WORLD_WATER_UNDERWATER_H

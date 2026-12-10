//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_SPLASHES_H
#define SR_ENGINE_WORLD_WATER_SPLASHES_H

#include <Engine/World/Terrain.h>
#include <Engine/World/WaterMeshes.h>

#include <Utils/ECS/GameObject.h>

namespace SR_GRAPH_NS {
    class ParticleSystem;
}

namespace SR_CORE_NS {
    /// Брызги в местах удара струй (WaterMeshes::ForEachSplash): экземпляр префаба с ParticleSystem ("Water Splashes" под
    /// пулом чанков) стоит у наблюдателя, его ось Y - "вверх" там, а частицы рождаются EmitAt в точках удара. Своё излучение
    /// эффекта выключено.
    class WaterSplashes : public SR_UTILS_NS::NonCopyable {
    public:
        /// rate - частиц в секунду у струи сечением во всю клетку
        void Update(Terrain& terrain, const SR_UTILS_NS::Path& prefab, float_t rate, WaterMeshes& meshes, float_t dt);
        /// count частиц сразу в точке position (координаты террейна); после Update этого кадра
        void Burst(const Terrain& terrain, const SR_MATH_NS::FVector3& position, uint32_t count);
        void Destroy();

    private:
        SR_NODISCARD bool CreateObject(Terrain& terrain, const SR_UTILS_NS::Path& prefab);

    private:
        SR_UTILS_NS::GameObject::Ptr m_object;
        SR_HTYPES_NS::Ref<SR_GRAPH_NS::ParticleSystem> m_particles;
        /// Префаб объекта; с ошибкой он не создаётся заново, пока путь не сменится
        SR_UTILS_NS::Path m_prefab;
        bool m_isFailed = false;

    };
}

#endif //SR_ENGINE_WORLD_WATER_SPLASHES_H

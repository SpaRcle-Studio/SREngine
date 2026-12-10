//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterSplashes.h>

#include <Graphics/Particles/ParticleSystem.h>

#include <Utils/ECS/Prefab.h>
#include <Utils/ECS/Transform.h>
#include <Utils/Resources/ResourceManager.h>

namespace SR_CORE_NS {
    bool WaterSplashes::CreateObject(Terrain& terrain, const SR_UTILS_NS::Path& prefab) {
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (!pPool) {
            return false;
        }

        m_isFailed = true;

        auto&& pPrefab = CoreResLoader::Load<SR_UTILS_NS::Prefab>(prefab);
        if (!pPrefab) {
            SR_ERROR("WaterSplashes::CreateObject() : failed to load prefab '{}'!", prefab.ToStringRef());
            return false;
        }

        pPrefab->AddUsePoint();
        auto&& pInstance = pPrefab->Instance(pPool->GetScenePtr());
        pPrefab->RemoveUsePoint();

        pPool->SetChildrenTransient(true);
        if (!pInstance || !pPool->AddChild(pInstance)) {
            SR_ERROR("WaterSplashes::CreateObject() : failed to instance prefab '{}'!", prefab.ToStringRef());
            return false;
        }

        m_object = pInstance.DynamicCast<SR_UTILS_NS::GameObject>();
        m_particles = m_object ? m_object->GetComponent<SR_GRAPH_NS::ParticleSystem>() : SR_HTYPES_NS::Ref<SR_GRAPH_NS::ParticleSystem>();
        if (!m_particles) {
            SR_ERROR("WaterSplashes::CreateObject() : prefab '{}' has no ParticleSystem on its root!", prefab.ToStringRef());
            pInstance->Destroy();
            Destroy();
            return false;
        }

        m_object->SetName("Water Splashes");
        m_particles->SetEmissionScale(0.f);
        m_isFailed = false;
        return true;
    }

    void WaterSplashes::Update(Terrain& terrain, const SR_UTILS_NS::Path& prefab, float_t rate, WaterMeshes& meshes, float_t dt) {
        if (prefab != m_prefab) {
            Destroy();
            m_prefab = prefab;
            m_isFailed = false;
        }

        if (prefab.empty()) {
            Destroy();
            return;
        }

        if (m_object && m_object->IsDestroyed()) {
            Destroy();
        }

        if (!m_object && (m_isFailed || !CreateObject(terrain, prefab))) {
            return;
        }

        /// Ускорение частиц берётся у эмиттера, а их скорость рождения - в его осях
        const SR_MATH_NS::FVector3 observer = terrain.GetObserver().position;
        const SR_MATH_NS::FVector3 up = terrain.GetLocalUpDirection(observer);
        const SR_MATH_NS::FVector3 axisY(0.f, 1.f, 0.f);

        auto&& pTransform = m_object->GetTransform();
        pTransform->SetTranslation(observer);
        pTransform->SetRotation(SR_MATH_NS::Quaternion::IsFromToRotationValid(axisY, up) ? SR_MATH_NS::Quaternion::FromToRotation(axisY, up) : SR_MATH_NS::Quaternion::Identity());

        const SR_MATH_NS::FVector3 origin = terrain.GetTerrainOrigin();

        meshes.ForEachSplash([this, rate, dt, &origin](WaterMeshSplash& splash) {
            splash.pending += rate * splash.strength * dt;
            if (splash.pending < 1.f) {
                return;
            }

            const uint32_t count = static_cast<uint32_t>(splash.pending);
            splash.pending -= static_cast<float_t>(count);
            m_particles->EmitAt(splash.position + origin, SR_MATH_NS::FVector3(0.f), count);
        });
    }

    void WaterSplashes::Burst(const Terrain& terrain, const SR_MATH_NS::FVector3& position, uint32_t count) {
        if (!m_particles || !m_object || m_object->IsDestroyed() || count == 0) {
            return;
        }
        m_particles->EmitAt(position + terrain.GetTerrainOrigin(), SR_MATH_NS::FVector3(0.f), count);
    }

    void WaterSplashes::Destroy() {
        if (m_object && !m_object->IsDestroyed()) {
            m_object->Destroy();
        }
        m_object = nullptr;
        m_particles = nullptr;
    }
}

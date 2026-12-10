//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterDrops.h>

#include <Graphics/Types/Geometry/ProceduralMesh.h>

#include <Utils/ECS/Transform.h>

namespace SR_CORE_NS {
    /// Вытягивание шара по скорости на м/с и наибольшее
    static constexpr float_t WATER_DROP_STRETCH = 0.02f;
    static constexpr float_t WATER_DROP_MAX_STRETCH = 0.35f;
    /// Колыхание шара: доля радиуса и частота (рад/с)
    static constexpr float_t WATER_DROP_WOBBLE = 0.05f;
    static constexpr float_t WATER_DROP_WOBBLE_RATE = 7.f;
    static constexpr uint32_t WATER_DROP_RINGS = 12;
    static constexpr uint32_t WATER_DROP_SEGMENTS = 20;

    void WaterDrops::BuildSphere() {
        if (!m_sphereIndices.empty()) {
            return;
        }

        m_sphereVertices.SetLayout(SR_UTILS_NS::VertexLayoutDescription()
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Position, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Normal, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Position1, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Custom0, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Custom1, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
        );
        m_sphereVertices.Allocate(static_cast<uint64_t>(WATER_DROP_RINGS + 1) * WATER_DROP_SEGMENTS);

        for (uint32_t ring = 0; ring <= WATER_DROP_RINGS; ++ring) {
            const float_t polar = static_cast<float_t>(ring) / static_cast<float_t>(WATER_DROP_RINGS) * static_cast<float_t>(SR_PI);
            for (uint32_t segment = 0; segment < WATER_DROP_SEGMENTS; ++segment) {
                const float_t azimuth = static_cast<float_t>(segment) / static_cast<float_t>(WATER_DROP_SEGMENTS) * static_cast<float_t>(SR_PI) * 2.f;
                const SR_MATH_NS::FVector3 point(std::sin(polar) * std::cos(azimuth), std::cos(polar), std::sin(polar) * std::sin(azimuth));
                const uint64_t vertex = static_cast<uint64_t>(ring) * WATER_DROP_SEGMENTS + segment;

                m_sphereVertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Position, point);
                m_sphereVertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Normal, point);
                m_sphereVertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Position1, point);
                m_sphereVertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Custom0, SR_MATH_NS::FVector3(0.f));
                m_sphereVertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Custom1, SR_MATH_NS::FVector3(0.f));
            }
        }

        for (uint32_t ring = 0; ring < WATER_DROP_RINGS; ++ring) {
            for (uint32_t segment = 0; segment < WATER_DROP_SEGMENTS; ++segment) {
                const uint32_t next = (segment + 1) % WATER_DROP_SEGMENTS;
                const uint32_t a = ring * WATER_DROP_SEGMENTS + segment;
                const uint32_t b = ring * WATER_DROP_SEGMENTS + next;
                const uint32_t c = (ring + 1) * WATER_DROP_SEGMENTS + segment;
                const uint32_t d = (ring + 1) * WATER_DROP_SEGMENTS + next;
                m_sphereIndices.emplace_back(a);
                m_sphereIndices.emplace_back(b);
                m_sphereIndices.emplace_back(c);
                m_sphereIndices.emplace_back(c);
                m_sphereIndices.emplace_back(b);
                m_sphereIndices.emplace_back(d);
            }
        }
    }

    bool WaterDrops::CreateObject(Terrain& terrain, SR_UTILS_NS::StringAtom layer, Drop& drop) {
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (!pPool) {
            return false;
        }

        BuildSphere();

        pPool->SetChildrenTransient(true);
        drop.object = pPool->CreateChild("Water Drop");
        if (!drop.object) {
            return false;
        }

        auto&& pMesh = drop.object->AddComponent<SR_GTYPES_NS::ProceduralMesh>();
        if (!pMesh) {
            SR_ERROR("WaterDrops::CreateObject() : failed to add water drop mesh!");
            drop.object->Destroy();
            drop.object = nullptr;
            return false;
        }

        drop.object->SetLayer(layer);
        pMesh->SetMaterial(m_material);
        pMesh->SetCastShadows(false);
        pMesh->SetUseColorBuffer(false);
        pMesh->SetIndexedVertices(m_sphereVertices);
        /// SetIndices копирует индексы
        pMesh->SetIndices(m_sphereIndices.data(), m_sphereIndices.size());
        return true;
    }

    void WaterDrops::Update(Terrain& terrain, const SR_UTILS_NS::Path& material, SR_UTILS_NS::StringAtom layer,
        const SR_UTILS_NS::Vector<WaterProjectile>& projectiles, float_t cellVolume, float_t dt
    ) {
        if (material.empty()) {
            Destroy();
            return;
        }

        if (projectiles.empty()) {
            DestroyDrops();
            return;
        }

        if (m_materialPath != material) {
            DestroyDrops();
            m_materialPath = material;
            m_material = SR_GRAPH_NS::Material::Load(material);
        }

        if (!m_material) {
            return;
        }

        m_time += dt;

        m_used.assign(m_drops.size(), 0);
        m_next.clear();

        const SR_MATH_NS::FVector3 axisY(0.f, 1.f, 0.f);

        for (auto&& projectile : projectiles) {
            Drop drop;
            bool isFound = false;
            for (uint64_t i = 0; i < m_drops.size(); ++i) {
                if (m_used[i] == 0 && m_drops[i].id == projectile.id) {
                    m_used[i] = 1;
                    drop = m_drops[i];
                    isFound = true;
                    break;
                }
            }

            if (!isFound) {
                drop.id = projectile.id;
                drop.phase = m_nextPhase;
                m_nextPhase += 2.4f;
            }

            if ((!drop.object || drop.object->IsDestroyed()) && !CreateObject(terrain, layer, drop)) {
                continue;
            }

            const float_t radius = WaterProjectiles::GetRadius(projectile.mass, cellVolume);
            const float_t speed = projectile.velocity.Length();

            /// Объём шара сохраняется: вдоль скорости он длиннее, поперёк - тоньше
            const float_t stretch = 1.f + std::min(speed * WATER_DROP_STRETCH, WATER_DROP_MAX_STRETCH);
            const float_t wobble = 1.f + WATER_DROP_WOBBLE * std::sin(m_time * WATER_DROP_WOBBLE_RATE + drop.phase);
            const float_t across = radius / std::sqrt(stretch) * wobble;
            const float_t along = radius * stretch / (wobble * wobble);

            SR_MATH_NS::Quaternion rotation = SR_MATH_NS::Quaternion::Identity();
            if (speed > 0.1f) {
                const SR_MATH_NS::FVector3 direction = projectile.velocity / speed;
                if (SR_MATH_NS::Quaternion::IsFromToRotationValid(axisY, direction)) {
                    rotation = SR_MATH_NS::Quaternion::FromToRotation(axisY, direction);
                }
            }

            auto&& pTransform = drop.object->GetTransform();
            pTransform->SetTranslation(projectile.position);
            pTransform->SetRotation(rotation);
            pTransform->SetScale(SR_MATH_NS::FVector3(across, along, across));

            m_next.emplace_back(drop);
        }

        for (uint64_t i = 0; i < m_drops.size(); ++i) {
            if (m_used[i] == 0 && m_drops[i].object && !m_drops[i].object->IsDestroyed()) {
                m_drops[i].object->Destroy();
            }
        }

        m_drops.swap(m_next);
        m_next.clear();
    }

    void WaterDrops::DestroyDrops() {
        for (auto&& drop : m_drops) {
            if (drop.object && !drop.object->IsDestroyed()) {
                drop.object->Destroy();
            }
        }
        m_drops.clear();
        m_next.clear();
    }

    void WaterDrops::Destroy() {
        DestroyDrops();
        m_material = nullptr;
        m_materialPath = SR_UTILS_NS::Path();
    }
}

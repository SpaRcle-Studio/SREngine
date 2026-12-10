//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterUnderwater.h>

#include <Graphics/Types/Geometry/ProceduralMesh.h>

#include <Utils/ECS/Transform.h>
#include <Utils/Common/Vertices.h>

namespace SR_CORE_NS {
    void WaterUnderwater::Update(const Terrain& terrain, const SR_UTILS_NS::Path& material, SR_UTILS_NS::StringAtom layer,
        const SR_MATH_NS::FVector3& observer, bool isVolumeNeeded
    ) {
        if (material.empty()) {
            Destroy();
            return;
        }

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (!pPool) {
            return;
        }

        if (!m_object || m_object->IsDestroyed()) {
            pPool->SetChildrenTransient(true);
            m_object = pPool->CreateChild("Water Volume");
            if (!m_object) {
                return;
            }

            m_mesh = m_object->AddComponent<SR_GTYPES_NS::ProceduralMesh>();
            if (!m_mesh) {
                SR_ERROR("WaterUnderwater::Update() : failed to add water volume mesh!");
                Destroy();
                return;
            }

            m_object->SetLayer(layer);
            m_mesh->SetMaterial(material);
            m_mesh->SetCastShadows(false);
            m_mesh->SetUseColorBuffer(false);
            BuildMesh();

            m_object->SetEnabled(isVolumeNeeded);
            m_isEnabled = isVolumeNeeded;
        }
        else if (isVolumeNeeded != m_isEnabled) {
            m_object->SetEnabled(isVolumeNeeded);
            m_isEnabled = isVolumeNeeded;
        }

        m_object->GetTransform()->SetTranslation(observer);
    }

    void WaterUnderwater::BuildMesh() {
        if (!m_mesh) {
            return;
        }

        /// Сфера вокруг камеры дальше ближней плоскости: закрывает весь экран при любом направлении взгляда.
        /// Толщу до сцены и до поверхности считает шейдер
        constexpr uint32_t rings = 8;
        constexpr uint32_t segments = 12;
        constexpr float_t radius = 2.f;

        SR_UTILS_NS::VertexDataBuffer vertices;
        vertices.SetLayout(SR_UTILS_NS::VertexLayoutDescription()
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Position, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
        );
        vertices.Allocate(static_cast<uint64_t>(rings + 1) * segments);

        for (uint32_t ring = 0; ring <= rings; ++ring) {
            const float_t polar = static_cast<float_t>(ring) / static_cast<float_t>(rings) * static_cast<float_t>(SR_PI);
            for (uint32_t segment = 0; segment < segments; ++segment) {
                const float_t azimuth = static_cast<float_t>(segment) / static_cast<float_t>(segments) * static_cast<float_t>(SR_PI) * 2.f;
                const SR_MATH_NS::FVector3 point(
                    radius * std::sin(polar) * std::cos(azimuth),
                    radius * std::cos(polar),
                    radius * std::sin(polar) * std::sin(azimuth)
                );
                vertices.SetVertexT(ring * segments + segment, SR_UTILS_NS::VertexAttribute::Position, point);
            }
        }

        SR_HTYPES_NS::FastMemoryArray<uint32_t> indices;
        indices.resize(static_cast<uint64_t>(rings) * segments * 6);
        uint64_t index = 0;

        for (uint32_t ring = 0; ring < rings; ++ring) {
            for (uint32_t segment = 0; segment < segments; ++segment) {
                const uint32_t next = (segment + 1) % segments;
                const uint32_t a = ring * segments + segment;
                const uint32_t b = ring * segments + next;
                const uint32_t c = (ring + 1) * segments + segment;
                const uint32_t d = (ring + 1) * segments + next;
                indices[index++] = a;
                indices[index++] = b;
                indices[index++] = c;
                indices[index++] = c;
                indices[index++] = b;
                indices[index++] = d;
            }
        }

        m_mesh->SetIndexedVertices(vertices);
        m_mesh->SetIndices(indices.data(), indices.size());
    }

    void WaterUnderwater::Destroy() {
        if (m_object && !m_object->IsDestroyed()) {
            m_object->Destroy();
        }
        m_object = nullptr;
        m_mesh = nullptr;
    }
}

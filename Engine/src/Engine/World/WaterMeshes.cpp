//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterMeshes.h>
#include <Engine/World/WaterGrid.h>

#include <Graphics/Render/ShaderGlobals.h>
#include <Graphics/Types/Geometry/ProceduralMesh.h>

#include <Utils/ECS/Transform.h>

namespace SR_CORE_NS {
    /// Меши блоков перестраиваются не чаще (с), между постройками вершины идут от прежнего положения к новому
    static constexpr float_t WATER_MESH_REBUILD_INTERVAL = 0.2f;
    static const SR_UTILS_NS::String WATER_MESH_BLEND_NAME = "waterMeshBlend";

    bool WaterMeshes::IsNeeded(const WaterBlock* pBlock, const SR_MATH_NS::IVector3& center, uint32_t radius) {
        return pBlock && pBlock->isSimulated && pBlock->hasWater && WaterGrid::Chebyshev(pBlock->coord - center) <= static_cast<int32_t>(radius);
    }

    void WaterMeshes::AddTime(float_t dt) {
        m_jobTime = std::min(m_jobTime + dt, WATER_MESH_REBUILD_INTERVAL);
    }

    bool WaterMeshes::Collect(Terrain& terrain, const SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>& blocks,
        const SR_UTILS_NS::Path& material, uint32_t radius, float_t dt
    ) {
        AddTime(dt);

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (material.empty() || !pPool) {
            Destroy();
            return false;
        }

        SR_TRACY_ZONE;

        auto&& findBlock = [&blocks](const SR_MATH_NS::IVector3& coord) -> const WaterBlock* {
            auto&& pIt = blocks.find(coord);
            return pIt == blocks.end() ? nullptr : pIt->second.Get();
        };

        const SR_MATH_NS::IVector3 center = WaterGrid::GetBlockOf(WaterGrid::GetNearestPoint(terrain, terrain.GetObserver().position));

        for (auto pIt = m_entries.begin(); pIt != m_entries.end(); ) {
            if (IsNeeded(findBlock(pIt->first), center, radius)) {
                ++pIt;
                continue;
            }

            if (pIt->second.object && !pIt->second.object->IsDestroyed()) {
                pIt->second.object->Destroy();
            }
            pIt = m_entries.erase(pIt);
        }

        if (m_jobTime < WATER_MESH_REBUILD_INTERVAL) {
            return false;
        }

        /// Меш блока зависит от клеток соседей у границы: с изменившимся блоком перестраиваются и они, иначе шов между
        /// мешами разных состояний воды разошёлся бы
        m_changed.clear();
        for (auto&& [coord, pBlock] : blocks) {
            if (!IsNeeded(pBlock.Get(), center, radius)) {
                continue;
            }

            auto&& pIt = m_entries.find(coord);
            if (pIt == m_entries.end() || pIt->second.version != pBlock->version) {
                m_changed.emplace_back(coord);
            }
        }

        m_rebuild.clear();
        for (auto&& coord : m_changed) {
            for (int32_t z = -1; z <= 1; ++z) {
                for (int32_t y = -1; y <= 1; ++y) {
                    for (int32_t x = -1; x <= 1; ++x) {
                        const SR_MATH_NS::IVector3 neighbour = coord + SR_MATH_NS::IVector3(x, y, z);
                        if (IsNeeded(findBlock(neighbour), center, radius)) {
                            m_rebuild.insert(neighbour);
                        }
                    }
                }
            }
        }

        for (auto&& [coord, entry] : m_entries) {
            if (entry.isMoving) {
                m_rebuild.insert(coord);
            }
        }

        if (m_rebuild.empty()) {
            return false;
        }

        const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator->GetVoxelSize();
        const bool isSphere = terrain.GetShape() == TerrainShape::Sphere;
        const SR_MATH_NS::FVector3 sphereCenter = terrain.GetSphereCenter();

        m_jobsCount = 0;
        for (auto&& coord : m_rebuild) {
            const WaterBlock* pBlock = findBlock(coord);

            if (m_jobsCount >= m_jobs.size()) {
                m_jobs.emplace_back();
            }
            auto&& job = m_jobs[m_jobsCount++];

            job.coord = coord;
            job.version = pBlock->version;
            job.settings.blockCoord = coord;
            job.settings.blockSize = WaterBlock::SIZE;
            job.settings.voxelSize = voxelSize;
            job.settings.isSphere = isSphere;
            job.settings.sphereCenter = sphereCenter;
            /// Вершины от начала блока: в координатах террейна на радиусе планеты float теряет миллиметры
            job.settings.origin = WaterGrid::GetPointPosition(terrain, coord * WaterBlock::SIZE);
            job.settings.minFill = SR_WATER_SURFACE_MIN_FILL;

            job.previous.clear();
            auto&& pIt = m_entries.find(coord);
            if (pIt != m_entries.end()) {
                job.previous.swap(pIt->second.corners);
            }
        }

        m_jobTime = 0.f;
        return true;
    }

    void WaterMeshes::Build(const SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>& blocks) {
        SR_TRACY_ZONE;

        const WaterBlock* pCached = nullptr;
        SR_MATH_NS::IVector3 cachedCoord;
        bool hasCached = false;

        const WaterMeshBuilder::CellFunction cells = [&blocks, &pCached, &cachedCoord, &hasCached](const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) {
            const SR_MATH_NS::IVector3 coord = WaterGrid::GetBlockOf(point);
            if (!hasCached || coord != cachedCoord) {
                hasCached = true;
                cachedCoord = coord;
                auto&& pIt = blocks.find(coord);
                pCached = pIt == blocks.end() ? nullptr : pIt->second.Get();
            }

            const WaterBlock* pBlock = pCached;
            if (!pBlock) {
                return false;
            }

            const SR_MATH_NS::IVector3 inBlock = point - coord * WaterBlock::SIZE;
            const int32_t index = WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z);
            cell.fill = pBlock->fill[index];
            cell.level = pBlock->level[index];
            cell.ground = pBlock->ground[index];

            const int8_t* pFlow = &pBlock->flow[static_cast<uint64_t>(index) * 3];
            cell.flow = SR_MATH_NS::FVector3(pFlow[0], pFlow[1], pFlow[2]) * (SR_WATER_MAX_FLOW / 127.f);
            return true;
        };

        const SR_UTILS_NS::VertexLayoutDescription layout = SR_UTILS_NS::VertexLayoutDescription()
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Position, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Normal, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Position1, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Custom0, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Custom1, SR_UTILS_NS::VertexAttributeFormat::Float32, 3);

        for (uint32_t i = 0; i < m_jobsCount; ++i) {
            auto&& job = m_jobs[i];
            m_builder.Build(job.settings, cells, job.previous);

            auto&& vertices = m_builder.GetVertices();
            auto&& previousVertices = m_builder.GetPreviousVertices();
            auto&& normals = m_builder.GetNormals();
            auto&& flows = m_builder.GetFlows();
            auto&& previousFlows = m_builder.GetPreviousFlows();

            job.isMoving = false;
            job.indices.assign(m_builder.GetIndices().begin(), m_builder.GetIndices().end());
            job.corners.swap(m_builder.GetCorners());

            job.vertices.SetLayout(layout);
            job.vertices.Allocate(vertices.size());
            for (uint64_t vertex = 0; vertex < vertices.size(); ++vertex) {
                job.vertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Position, vertices[vertex]);
                job.vertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Normal, normals[vertex]);
                job.vertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Position1, previousVertices[vertex]);
                job.vertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Custom0, flows[vertex]);
                job.vertices.SetVertexT(vertex, SR_UTILS_NS::VertexAttribute::Custom1, previousFlows[vertex]);

                if (!job.isMoving && (!vertices[vertex].IsEquals(previousVertices[vertex], 1e-5f) || !flows[vertex].IsEquals(previousFlows[vertex], 1e-5f))) {
                    job.isMoving = true;
                }
            }
        }
    }

    void WaterMeshes::Apply(Terrain& terrain, const SR_UTILS_NS::Path& material, SR_UTILS_NS::StringAtom layer) {
        SR_TRACY_ZONE;

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (material.empty() || !pPool) {
            m_jobsCount = 0;
            return;
        }

        for (uint32_t i = 0; i < m_jobsCount; ++i) {
            auto&& job = m_jobs[i];

            if (job.indices.empty()) {
                auto&& pIt = m_entries.find(job.coord);
                if (pIt != m_entries.end()) {
                    if (pIt->second.object && !pIt->second.object->IsDestroyed()) {
                        pIt->second.object->Destroy();
                    }
                    m_entries.erase(pIt);
                }
                continue;
            }

            auto&& entry = m_entries[job.coord];
            if (!entry.object || entry.object->IsDestroyed()) {
                pPool->SetChildrenTransient(true);
                entry.object = pPool->CreateChild("Water Mesh");
                if (!entry.object) {
                    m_entries.erase(job.coord);
                    continue;
                }

                entry.mesh = entry.object->AddComponent<SR_GTYPES_NS::ProceduralMesh>();
                if (!entry.mesh) {
                    SR_ERROR("WaterMeshes::Apply() : failed to add water mesh!");
                    entry.object->Destroy();
                    m_entries.erase(job.coord);
                    continue;
                }

                entry.object->SetLayer(layer);
                entry.mesh->SetMaterial(material);
                entry.mesh->SetCastShadows(false);
                entry.mesh->SetUseColorBuffer(false);
                entry.object->GetTransform()->SetTranslation(job.settings.origin);
            }

            entry.mesh->SetIndexedVertices(job.vertices);
            /// SetIndices копирует индексы
            entry.mesh->SetIndices(job.indices.data(), job.indices.size());
            entry.version = job.version;
            entry.corners.swap(job.corners);
            entry.isMoving = job.isMoving;
        }

        m_jobsCount = 0;
        m_blendTime = 0.f;
        UpdateBlend(0.f);
    }

    void WaterMeshes::UpdateBlend(float_t dt) {
        m_blendTime = std::min(m_blendTime + dt, WATER_MESH_REBUILD_INTERVAL);
        const float_t blend = m_blendTime / WATER_MESH_REBUILD_INTERVAL;
        SR_GRAPH_NS::ShaderGlobals::Instance().SetVector(WATER_MESH_BLEND_NAME, blend, 0.f, 0.f, 0.f);
    }

    void WaterMeshes::Destroy() {
        for (auto&& [coord, entry] : m_entries) {
            if (entry.object && !entry.object->IsDestroyed()) {
                entry.object->Destroy();
            }
        }
        m_entries.clear();
    }
}

//
// Created by Monika on 08.12.2026.
//

#include <Engine/World/WaterSystem.h>

#include <Graphics/Render/ShaderGlobals.h>
#include <Graphics/Types/Geometry/ProceduralMesh.h>

#include <Utils/ECS/Transform.h>
#include <Utils/Common/Vertices.h>

#include <Codegen/WaterSystem.generated.hpp>

namespace SR_CORE_NS {
    static int32_t WaterFloorDiv(int32_t value, int32_t divisor) {
        return value >= 0 ? value / divisor : (value - divisor + 1) / divisor;
    }

    static int32_t WaterBlockIndex(int32_t x, int32_t y, int32_t z) {
        return (z * WaterBlock::SIZE + y) * WaterBlock::SIZE + x;
    }

    Terrain* WaterSystem::GetTerrain() const {
        auto&& pGameObject = GetGameObject();
        if (!pGameObject) {
            return nullptr;
        }
        return pGameObject->GetComponent<Terrain>().Get();
    }

    SR_MATH_NS::IVector3 WaterSystem::GetBlockOf(const SR_MATH_NS::IVector3& point) {
        return SR_MATH_NS::IVector3(
            WaterFloorDiv(point.x, WaterBlock::SIZE),
            WaterFloorDiv(point.y, WaterBlock::SIZE),
            WaterFloorDiv(point.z, WaterBlock::SIZE)
        );
    }

    SR_MATH_NS::IVector3 WaterSystem::GetNearestPoint(const Terrain& terrain, const SR_MATH_NS::FVector3& localPosition) const {
        /// Точка сетки d лежит на (d - 0.5) * voxelSize
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator ? pChunkGenerator->GetVoxelSize() : SR_MATH_NS::FVector3(1.f);
        return SR_MATH_NS::IVector3(
            static_cast<int32_t>(std::floor(localPosition.x / voxelSize.x + 1.f)),
            static_cast<int32_t>(std::floor(localPosition.y / voxelSize.y + 1.f)),
            static_cast<int32_t>(std::floor(localPosition.z / voxelSize.z + 1.f))
        );
    }

    SR_MATH_NS::FVector3 WaterSystem::GetPointPosition(const Terrain& terrain, const SR_MATH_NS::IVector3& point) const {
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator ? pChunkGenerator->GetVoxelSize() : SR_MATH_NS::FVector3(1.f);
        return SR_MATH_NS::FVector3(
            (static_cast<float_t>(point.x) - 0.5f) * voxelSize.x,
            (static_cast<float_t>(point.y) - 0.5f) * voxelSize.y,
            (static_cast<float_t>(point.z) - 0.5f) * voxelSize.z
        );
    }

    const WaterBlock* WaterSystem::FindBlock(const SR_MATH_NS::IVector3& coord) const {
        auto&& pIt = m_blocks.find(coord);
        if (pIt == m_blocks.end()) {
            return nullptr;
        }
        return pIt->second.Get();
    }

    /// ------------------------------------------ обновление ------------------------------------------

    void WaterSystem::Update(float_t dt) {
        SR_TRACY_ZONE;

        Super::Update(dt);

        Terrain* pTerrain = GetTerrain();
        if (!pTerrain) {
            return;
        }

        m_queries.SetValuesShader(m_waterShader);
        m_queries.SetMaxInFlight(m_maxQueriesInFlight);

        m_queries.Update([this, pTerrain](const TerrainDensityQueryResult& result) {
            ApplyQueryResult(*pTerrain, result);
        });

        UpdateDensityChanges(*pTerrain);

        const SR_MATH_NS::IVector3 center = GetBlockOf(GetNearestPoint(*pTerrain, pTerrain->GetObserver().position));
        ReleaseFarBlocks(center);
        RequestBlocks(*pTerrain, center);

        UpdateSurface(*pTerrain);
    }

    void WaterSystem::OnDisable() {
        m_queries.Shutdown();
        m_blocks.clear();
        m_dirtyBlocks.clear();
        DestroySurface();
        Super::OnDisable();
    }

    void WaterSystem::OnDestroy() {
        m_queries.Shutdown();
        DestroySurface();
        Super::OnDestroy();
    }

    void WaterSystem::UpdateDensityChanges(Terrain& terrain) {
        const uint64_t revision = terrain.GetDensityRevision();
        if (revision == m_densityRevision) {
            return;
        }

        const bool isComplete = terrain.ForEachDensityChangeSince(m_densityRevision, [&](const SR_MATH_NS::AABB& bounds) {
            const SR_MATH_NS::IVector3 minBlock = GetBlockOf(GetNearestPoint(terrain, bounds.min) - SR_MATH_NS::IVector3(1));
            const SR_MATH_NS::IVector3 maxBlock = GetBlockOf(GetNearestPoint(terrain, bounds.max) + SR_MATH_NS::IVector3(1));

            for (int32_t z = minBlock.z; z <= maxBlock.z; ++z) {
                for (int32_t y = minBlock.y; y <= maxBlock.y; ++y) {
                    for (int32_t x = minBlock.x; x <= maxBlock.x; ++x) {
                        const SR_MATH_NS::IVector3 coord(x, y, z);
                        if (!FindBlock(coord)) {
                            continue;
                        }

                        auto&& pIt = std::find_if(m_dirtyBlocks.begin(), m_dirtyBlocks.end(), [&coord](const DirtyBlock& dirty) {
                            return dirty.coord == coord;
                        });
                        if (pIt != m_dirtyBlocks.end()) {
                            pIt->densityRevision = revision;
                        }
                        else {
                            m_dirtyBlocks.emplace_back(DirtyBlock { coord, revision });
                        }
                    }
                }
            }
        });

        /// Изменений больше, чем помнит террейн: пересчитывается всё
        if (!isComplete) {
            m_dirtyBlocks.clear();
            for (auto&& [coord, pBlock] : m_blocks) {
                m_dirtyBlocks.emplace_back(DirtyBlock { coord, revision });
            }
        }

        m_densityRevision = revision;
    }

    void WaterSystem::RequestBlocks(Terrain& terrain, const SR_MATH_NS::IVector3& center) {
        SR_TRACY_ZONE;

        const int32_t radius = static_cast<int32_t>(m_blocksRadius);

        for (auto&& dirty : m_dirtyBlocks) {
            if (!m_queries.CanBegin()) {
                return;
            }
            if (!m_queries.IsPending(dirty.coord)) {
                m_queries.Begin(terrain, dirty.coord);
            }
        }

        for (int32_t distance = 0; distance <= radius; ++distance) {
            for (int32_t z = -distance; z <= distance; ++z) {
                for (int32_t y = -distance; y <= distance; ++y) {
                    for (int32_t x = -distance; x <= distance; ++x) {
                        if (std::max({ std::abs(x), std::abs(y), std::abs(z) }) != distance) {
                            continue;
                        }

                        const SR_MATH_NS::IVector3 coord = center + SR_MATH_NS::IVector3(x, y, z);
                        if (FindBlock(coord) || m_queries.IsPending(coord)) {
                            continue;
                        }

                        if (!terrain.IsVolumeIntersects(SR_MATH_NS::AABB(
                            GetPointPosition(terrain, coord * WaterBlock::SIZE),
                            GetPointPosition(terrain, coord * WaterBlock::SIZE + SR_MATH_NS::IVector3(WaterBlock::SIZE))
                        ))) {
                            continue;
                        }

                        if (!m_queries.CanBegin() || !m_queries.Begin(terrain, coord)) {
                            return;
                        }
                    }
                }
            }
        }
    }

    void WaterSystem::ReleaseFarBlocks(const SR_MATH_NS::IVector3& center) {
        /// С запасом в блок: наблюдатель на границе блоков не перезапрашивает их на каждом шаге
        const int32_t keepRadius = static_cast<int32_t>(m_blocksRadius) + 1;

        for (auto pIt = m_blocks.begin(); pIt != m_blocks.end(); ) {
            const SR_MATH_NS::IVector3 offset = pIt->first - center;
            if (std::max({ std::abs(offset.x), std::abs(offset.y), std::abs(offset.z) }) > keepRadius) {
                const SR_MATH_NS::IVector3 coord = pIt->first;
                m_dirtyBlocks.erase(std::remove_if(m_dirtyBlocks.begin(), m_dirtyBlocks.end(), [&coord](const DirtyBlock& dirty) {
                    return dirty.coord == coord;
                }), m_dirtyBlocks.end());
                pIt = m_blocks.erase(pIt);
            }
            else {
                ++pIt;
            }
        }
    }

    void WaterSystem::ApplyQueryResult(Terrain& terrain, const TerrainDensityQueryResult& result) {
        SR_TRACY_ZONE;

        auto&& pGenerator = dynamic_cast<TerrainChunkDataMarchingCubesGenerator*>(terrain.GetChunkDataGenerator());
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        if (!pGenerator || !pChunkGenerator) {
            return;
        }

        const float_t isoLevel = pGenerator->GetIsoLevel();
        const float_t voxelHeight = std::max(pChunkGenerator->GetVoxelSize().y, 0.001f);

        auto&& pBlock = m_blocks[result.block];
        if (!pBlock) {
            pBlock = SR_UTILS_NS::RawPointerHolder<WaterBlock>(new WaterBlock());
        }

        pBlock->coord = result.block;
        pBlock->densityRevision = result.densityRevision;
        pBlock->version = ++m_nextVersion;
        pBlock->hasWater = false;

        constexpr int32_t axis = SR_TERRAIN_DENSITY_QUERY_AXIS;

        for (int32_t z = 0; z < WaterBlock::SIZE; ++z) {
            for (int32_t y = 0; y < WaterBlock::SIZE; ++y) {
                for (int32_t x = 0; x < WaterBlock::SIZE; ++x) {
                    const int32_t queryIndex = (z * axis + y) * axis + x;
                    const int32_t index = WaterBlockIndex(x, y, z);

                    const float_t depth = result.pValues ? result.pValues[queryIndex] : SR_WATER_NO_DEPTH;

                    /// Точка - центр клетки высотой в воксель. Вода в клетке - между грунтом и поверхностью водоёма
                    /// (высоты над точкой в метрах); плотность - глубина под грунтом в вокселях от isoLevel.
                    /// На мелководье центр клетки бывает в грунте, а вода в ней есть
                    const float_t groundTop = (result.pDensity[queryIndex] - isoLevel) * voxelHeight;
                    const float_t waterTop = std::min(depth, voxelHeight * 0.5f);
                    const float_t waterBottom = std::max(groundTop, -voxelHeight * 0.5f);
                    const float_t fill = std::clamp((waterTop - waterBottom) / voxelHeight, 0.f, 1.f);

                    pBlock->depth[index] = depth;
                    pBlock->fill[index] = static_cast<uint8_t>(fill * 255.f + 0.5f);
                    pBlock->hasWater = pBlock->hasWater || pBlock->fill[index] > 0;
                }
            }
        }

        m_dirtyBlocks.erase(std::remove_if(m_dirtyBlocks.begin(), m_dirtyBlocks.end(), [&result](const DirtyBlock& dirty) {
            return dirty.coord == result.block && result.densityRevision >= dirty.densityRevision;
        }), m_dirtyBlocks.end());
    }

    /// ------------------------------------------ запросы ------------------------------------------

    float_t WaterSystem::GetDepthAt(const SR_MATH_NS::FVector3& position) const {
        Terrain* pTerrain = GetTerrain();
        if (!pTerrain) {
            return SR_WATER_NO_DEPTH;
        }

        const SR_MATH_NS::FVector3 local = pTerrain->ToTerrainSpace(position);
        const SR_MATH_NS::IVector3 point = GetNearestPoint(*pTerrain, local);
        const SR_MATH_NS::IVector3 blockCoord = GetBlockOf(point);

        const WaterBlock* pBlock = FindBlock(blockCoord);
        if (!pBlock) {
            return SR_WATER_NO_DEPTH;
        }

        const SR_MATH_NS::IVector3 inBlock = point - blockCoord * WaterBlock::SIZE;
        const float_t depth = pBlock->depth[WaterBlockIndex(inBlock.x, inBlock.y, inBlock.z)];
        if (depth <= SR_WATER_NO_DEPTH * 0.5f) {
            return SR_WATER_NO_DEPTH;
        }

        /// Внутри клетки уровень водоёма постоянен: глубина меняется вдоль "вверх"
        const SR_MATH_NS::FVector3 up = pTerrain->GetLocalUpDirection(local);
        return depth + (GetPointPosition(*pTerrain, point) - local).Dot(up);
    }

    float_t WaterSystem::GetFillAt(const SR_MATH_NS::FVector3& position) const {
        Terrain* pTerrain = GetTerrain();
        auto&& pChunkGenerator = pTerrain ? pTerrain->GetChunkGenerator() : nullptr;
        if (!pChunkGenerator) {
            return 0.f;
        }

        const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator->GetVoxelSize();
        const SR_MATH_NS::FVector3 local = pTerrain->ToTerrainSpace(position);
        const SR_MATH_NS::FVector3 grid(local.x / voxelSize.x + 0.5f, local.y / voxelSize.y + 0.5f, local.z / voxelSize.z + 0.5f);
        const SR_MATH_NS::IVector3 base(
            static_cast<int32_t>(std::floor(grid.x)),
            static_cast<int32_t>(std::floor(grid.y)),
            static_cast<int32_t>(std::floor(grid.z))
        );
        const SR_MATH_NS::FVector3 t(grid.x - static_cast<float_t>(base.x), grid.y - static_cast<float_t>(base.y), grid.z - static_cast<float_t>(base.z));

        float_t result = 0.f;
        for (int32_t corner = 0; corner < 8; ++corner) {
            const SR_MATH_NS::IVector3 offset(corner & 1, (corner >> 1) & 1, (corner >> 2) & 1);
            const SR_MATH_NS::IVector3 point = base + offset;
            const SR_MATH_NS::IVector3 blockCoord = GetBlockOf(point);

            const WaterBlock* pBlock = FindBlock(blockCoord);
            if (!pBlock) {
                continue;
            }

            const SR_MATH_NS::IVector3 inBlock = point - blockCoord * WaterBlock::SIZE;
            const float_t fill = static_cast<float_t>(pBlock->fill[WaterBlockIndex(inBlock.x, inBlock.y, inBlock.z)]) / 255.f;

            const float_t weight = (offset.x ? t.x : 1.f - t.x) * (offset.y ? t.y : 1.f - t.y) * (offset.z ? t.z : 1.f - t.z);
            result += fill * weight;
        }

        return result;
    }

    bool WaterSystem::IsUnderwater(const SR_MATH_NS::FVector3& position) const {
        return GetDepthAt(position) > 0.f && GetFillAt(position) > 0.f;
    }

    float_t WaterSystem::RayCast(const SR_MATH_NS::FVector3& origin, const SR_MATH_NS::FVector3& direction, float_t maxDistance) const {
        Terrain* pTerrain = GetTerrain();
        auto&& pChunkGenerator = pTerrain ? pTerrain->GetChunkGenerator() : nullptr;
        if (!pChunkGenerator || maxDistance <= 0.f) {
            return -1.f;
        }

        const SR_MATH_NS::FVector3 dir = direction.Normalized();
        if (IsUnderwater(origin)) {
            return 0.f;
        }

        const float_t step = std::max(pChunkGenerator->GetVoxelSize().y * 0.25f, 0.05f);
        float_t previousDepth = GetDepthAt(origin);

        for (float_t distance = step; distance <= maxDistance + step * 0.5f; distance += step) {
            const float_t clamped = std::min(distance, maxDistance);
            const SR_MATH_NS::FVector3 point = origin + dir * clamped;
            const float_t depth = GetDepthAt(point);

            if (depth > 0.f && GetFillAt(point) > 0.f) {
                if (previousDepth <= 0.f && previousDepth > SR_WATER_NO_DEPTH * 0.5f) {
                    /// Глубина вдоль луча линейна: поверхность между двумя шагами
                    return clamped - step * depth / std::max(depth - previousDepth, 1e-5f);
                }
                return clamped;
            }

            previousDepth = depth;
        }

        return -1.f;
    }

    /// ------------------------------------------ поверхность ------------------------------------------

    void WaterSystem::UpdateSurface(Terrain& terrain) {
        if (m_surfaceMaterial.empty()) {
            DestroySurface();
            return;
        }

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (!pPool) {
            return;
        }

        /// Объект живёт под пулом чанков: его дети не сохраняются со сценой, локальные координаты - координаты террейна
        if (!m_surfaceObject || m_surfaceObject->IsDestroyed()) {
            pPool->SetChildrenTransient(true);
            m_surfaceObject = pPool->CreateChild("Water Surface");
            if (!m_surfaceObject) {
                return;
            }

            m_surfaceMesh = m_surfaceObject->AddComponent<SR_GTYPES_NS::ProceduralMesh>();
            if (!m_surfaceMesh) {
                SR_ERROR("WaterSystem::UpdateSurface() : failed to add water surface mesh!");
                DestroySurface();
                return;
            }

            m_surfaceObject->SetLayer(m_surfaceLayer);
            m_surfaceMesh->SetMaterial(m_surfaceMaterial);
            m_surfaceMesh->SetCastShadows(false);
            m_surfaceMesh->SetUseColorBuffer(false);
            m_surfaceMeshRadius = -1.f;
        }

        const SR_MATH_NS::FVector3 observer = terrain.GetObserver().position;
        const bool isSphere = terrain.GetShape() == TerrainShape::Sphere;

        SR_MATH_NS::FVector3 up(0.f, 1.f, 0.f);
        SR_MATH_NS::FVector3 base(observer.x, 0.f, observer.z);
        float_t meshRadius = 0.f;

        if (isSphere) {
            const SR_MATH_NS::FVector3 fromCenter = observer - terrain.GetSphereCenter();
            const float_t distance = std::max(fromCenter.Length(), 1.f);
            up = fromCenter / distance;

            /// Сетка строится на сфере радиуса наблюдателя и перестраивается при его смене больше чем на 1%:
            /// вершины на уровень воды переносит шейдер
            const bool isMeshValid = m_surfaceMeshRadius > 0.f && std::abs(distance - m_surfaceMeshRadius) < m_surfaceMeshRadius * 0.01f;
            meshRadius = isMeshValid ? m_surfaceMeshRadius : distance;

            base = terrain.GetSphereCenter() + up * meshRadius;
        }

        if (!SR_EQUALS(meshRadius, m_surfaceMeshRadius) || m_surfaceMeshRings != m_surfaceRings || m_surfaceMeshSegments != m_surfaceSegments) {
            BuildSurfaceMesh(meshRadius);
        }

        const SR_MATH_NS::FVector3 helper = std::abs(up.y) < 0.9f ? SR_MATH_NS::FVector3(0.f, 1.f, 0.f) : SR_MATH_NS::FVector3(1.f, 0.f, 0.f);
        const SR_MATH_NS::FVector3 right = helper.Cross(up).Normalized();
        const SR_MATH_NS::FVector3 forward = right.Cross(up).Normalized();

        auto&& pTransform = m_surfaceObject->GetTransform();
        pTransform->SetTranslation(base);
        pTransform->SetQuaternion(SR_MATH_NS::Quaternion::FromBasis(right, up, forward));

        UpdateShaderGlobals(terrain);
    }

    void WaterSystem::BuildSurfaceMesh(float_t radius) {
        SR_TRACY_ZONE;

        m_surfaceMeshRadius = radius;
        m_surfaceMeshRings = m_surfaceRings;
        m_surfaceMeshSegments = m_surfaceSegments;

        if (!m_surfaceMesh) {
            return;
        }

        const uint32_t rings = std::max<uint32_t>(m_surfaceRings, 2);
        const uint32_t segments = std::max<uint32_t>(m_surfaceSegments, 3);
        const float_t innerRadius = std::max(m_surfaceInnerRadius, 0.01f);
        const float_t outerRadius = std::max(m_surfaceDistance, innerRadius * 2.f);
        const float_t growth = std::pow(outerRadius / innerRadius, 1.f / static_cast<float_t>(rings - 1));

        SR_UTILS_NS::VertexDataBuffer vertices;
        vertices.SetLayout(SR_UTILS_NS::VertexLayoutDescription()
            .AddAttribute(SR_UTILS_NS::VertexAttribute::Position, SR_UTILS_NS::VertexAttributeFormat::Float32, 3)
        );
        vertices.Allocate(1 + static_cast<uint64_t>(rings) * segments);

        /// Кольцо на расстоянии distance по поверхности: на сфере - через угол от точки наблюдателя, начало - на поверхности
        auto&& ringPoint = [radius](float_t distance, float_t angle) -> SR_MATH_NS::FVector3 {
            if (radius <= 0.f) {
                return SR_MATH_NS::FVector3(distance * std::cos(angle), 0.f, distance * std::sin(angle));
            }
            const float_t arc = std::min(distance / radius, static_cast<float_t>(SR_PI) * 0.5f);
            const float_t planar = radius * std::sin(arc);
            return SR_MATH_NS::FVector3(planar * std::cos(angle), radius * std::cos(arc) - radius, planar * std::sin(angle));
        };

        vertices.SetVertexT(0, SR_UTILS_NS::VertexAttribute::Position, SR_MATH_NS::FVector3(0.f));

        float_t distance = innerRadius;
        for (uint32_t ring = 0; ring < rings; ++ring) {
            for (uint32_t segment = 0; segment < segments; ++segment) {
                const float_t angle = static_cast<float_t>(segment) / static_cast<float_t>(segments) * static_cast<float_t>(SR_PI) * 2.f;
                vertices.SetVertexT(1 + ring * segments + segment, SR_UTILS_NS::VertexAttribute::Position, ringPoint(distance, angle));
            }
            distance *= growth;
        }

        SR_HTYPES_NS::FastMemoryArray<uint32_t> indices;
        indices.resize(static_cast<uint64_t>(segments) * 3 + static_cast<uint64_t>(rings - 1) * segments * 6);
        uint64_t index = 0;

        for (uint32_t segment = 0; segment < segments; ++segment) {
            const uint32_t next = (segment + 1) % segments;
            indices[index++] = 0;
            indices[index++] = 1 + next;
            indices[index++] = 1 + segment;
        }

        for (uint32_t ring = 0; ring + 1 < rings; ++ring) {
            const uint32_t inner = 1 + ring * segments;
            const uint32_t outer = inner + segments;
            for (uint32_t segment = 0; segment < segments; ++segment) {
                const uint32_t next = (segment + 1) % segments;
                indices[index++] = inner + segment;
                indices[index++] = inner + next;
                indices[index++] = outer + segment;
                indices[index++] = outer + segment;
                indices[index++] = inner + next;
                indices[index++] = outer + next;
            }
        }

        m_surfaceMesh->SetIndexedVertices(vertices);
        m_surfaceMesh->SetIndices(indices.data(), indices.size());
    }

    void WaterSystem::UpdateShaderGlobals(const Terrain& terrain) {
        auto&& pGenerator = dynamic_cast<TerrainChunkDataMarchingCubesGenerator*>(terrain.GetChunkDataGenerator());
        if (!pGenerator) {
            return;
        }

        /// Шейдер поверхности видит параметры водоёмов те же, что у шейдера плотности
        auto&& parameters = pGenerator->GetDensityParameters();
        if (parameters == m_appliedParameters) {
            return;
        }

        auto&& globals = SR_GRAPH_NS::ShaderGlobals::Instance();
        for (auto&& parameter : parameters) {
            globals.SetVector(SR_UTILS_NS::String(parameter.name.c_str()), parameter.value.x, parameter.value.y, parameter.value.z, parameter.value.w);
        }

        m_appliedParameters = parameters;
    }

    void WaterSystem::DestroySurface() {
        if (m_surfaceObject && !m_surfaceObject->IsDestroyed()) {
            m_surfaceObject->Destroy();
        }
        m_surfaceObject = nullptr;
        m_surfaceMesh = nullptr;
        m_surfaceMeshRadius = -1.f;
        m_appliedParameters.clear();
    }
}

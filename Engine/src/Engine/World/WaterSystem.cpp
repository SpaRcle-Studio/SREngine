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
    static const SR_UTILS_NS::String WATER_SURFACE_INFO_NAME = "waterSurfaceInfo";
    static const SR_UTILS_NS::String WATER_SURFACE_ORIGIN_NAME = "waterSurfaceOrigin";
    static const SR_UTILS_NS::String WATER_SURFACE_BLOCKS_NAME = "waterSurfaceBlocks";
    static const SR_UTILS_NS::String WATER_SURFACE_COLUMNS_NAMES[4] = {
        "waterSurfaceColumns0", "waterSurfaceColumns1", "waterSurfaceColumns2", "waterSurfaceColumns3"
    };
    static const SR_UTILS_NS::String WATER_CAMERA_NAME = "waterCamera";

    /// Значений компьюта уровня воды на точку: глубина и признак водоёма
    static constexpr uint32_t WATER_VALUES_PER_POINT = 2;

    static int32_t WaterFloorDiv(int32_t value, int32_t divisor) {
        return value >= 0 ? value / divisor : (value - divisor + 1) / divisor;
    }

    static int32_t WaterBlockIndex(int32_t x, int32_t y, int32_t z) {
        return (z * WaterBlock::SIZE + y) * WaterBlock::SIZE + x;
    }

    static int32_t WaterChebyshev(const SR_MATH_NS::IVector3& offset) {
        return std::max({ std::abs(offset.x), std::abs(offset.y), std::abs(offset.z) });
    }

    static float_t WaterAxisValue(const SR_MATH_NS::FVector3& vector, int32_t axis) {
        return axis == 0 ? vector.x : (axis == 1 ? vector.y : vector.z);
    }

    /// Доля клетки высотой в воксель (точка - её центр) между грунтом и поверхностью водоёма (высоты над точкой в
    /// метрах); плотность - глубина под грунтом в вокселях от isoLevel. На мелководье центр клетки бывает в грунте,
    /// а вода в ней есть
    static uint8_t WaterCellFill(float_t density, float_t depth, float_t isoLevel, float_t voxelHeight) {
        const float_t groundTop = (density - isoLevel) * voxelHeight;
        const float_t waterTop = std::min(depth, voxelHeight * 0.5f);
        const float_t waterBottom = std::max(groundTop, -voxelHeight * 0.5f);
        const float_t fill = std::clamp((waterTop - waterBottom) / voxelHeight, 0.f, 1.f);
        return static_cast<uint8_t>(fill * 255.f + 0.5f);
    }

    static const std::array<SR_MATH_NS::IVector3, 6> WATER_DIRECTIONS = {
        SR_MATH_NS::IVector3(1, 0, 0), SR_MATH_NS::IVector3(-1, 0, 0),
        SR_MATH_NS::IVector3(0, 1, 0), SR_MATH_NS::IVector3(0, -1, 0),
        SR_MATH_NS::IVector3(0, 0, 1), SR_MATH_NS::IVector3(0, 0, -1)
    };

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

    WaterBlock* WaterSystem::FindMutableBlock(const SR_MATH_NS::IVector3& coord) {
        auto&& pIt = m_blocks.find(coord);
        if (pIt == m_blocks.end()) {
            return nullptr;
        }
        return pIt->second.Get();
    }

    bool WaterSystem::IsCameraUnderwater() const {
        return m_isCameraUnderwater;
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
        m_queries.SetValuesPerPoint(WATER_VALUES_PER_POINT);
        m_queries.SetMaxInFlight(m_maxQueriesInFlight);

        m_queries.Update([this, pTerrain](const TerrainDensityQueryResult& result) {
            ApplyQueryResult(*pTerrain, result);
        });

        UpdateDensityChanges(*pTerrain);

        const SR_MATH_NS::IVector3 center = GetBlockOf(GetNearestPoint(*pTerrain, pTerrain->GetObserver().position));
        CollectEditBlocks(*pTerrain, center);
        ReleaseFarBlocks(center);
        RequestBlocks(*pTerrain, center);

        UpdateFlood(*pTerrain);
        UpdateSurface(*pTerrain);
        UpdateSurfaceBlocks(*pTerrain, center);
        UpdateUnderwater(*pTerrain);
    }

    void WaterSystem::OnDisable() {
        m_queries.Shutdown();
        m_blocks.clear();
        m_dirtyBlocks.clear();
        m_editBlocks.clear();
        DestroySurface();
        DestroyVolume();
        Super::OnDisable();
    }

    void WaterSystem::OnDestroy() {
        m_queries.Shutdown();
        DestroySurface();
        DestroyVolume();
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

    void WaterSystem::CollectEditBlocks(const Terrain& terrain, const SR_MATH_NS::IVector3& center) {
        m_editBlocks.clear();

        const int32_t radius = static_cast<int32_t>(m_floodRadius);
        terrain.ForEachDensityEditBlock([this, &center, radius](const SR_MATH_NS::IVector3& coord) {
            if (WaterChebyshev(coord - center) <= radius) {
                m_editBlocks.insert(coord);
            }
        });
    }

    bool WaterSystem::IsNearEditBlock(const SR_MATH_NS::IVector3& coord) const {
        if (m_editBlocks.contains(coord)) {
            return true;
        }
        for (auto&& direction : WATER_DIRECTIONS) {
            if (m_editBlocks.contains(coord + direction)) {
                return true;
            }
        }
        return false;
    }

    bool WaterSystem::RequestBlock(Terrain& terrain, const SR_MATH_NS::IVector3& coord) {
        if (FindBlock(coord) || m_queries.IsPending(coord)) {
            return true;
        }

        if (!terrain.IsVolumeIntersects(SR_MATH_NS::AABB(
            GetPointPosition(terrain, coord * WaterBlock::SIZE),
            GetPointPosition(terrain, coord * WaterBlock::SIZE + SR_MATH_NS::IVector3(WaterBlock::SIZE))
        ))) {
            return true;
        }

        return m_queries.CanBegin() && m_queries.Begin(terrain, coord);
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

                        if (!RequestBlock(terrain, center + SR_MATH_NS::IVector3(x, y, z))) {
                            return;
                        }
                    }
                }
            }
        }

        /// Заливке нужны блоки с правками и их соседи: вода приходит в выкопанное через грани
        for (auto&& coord : m_editBlocks) {
            if (!RequestBlock(terrain, coord)) {
                return;
            }
            for (auto&& direction : WATER_DIRECTIONS) {
                if (!RequestBlock(terrain, coord + direction)) {
                    return;
                }
            }
        }
    }

    void WaterSystem::ReleaseFarBlocks(const SR_MATH_NS::IVector3& center) {
        /// С запасом в блок: наблюдатель на границе блоков не перезапрашивает их на каждом шаге
        const int32_t keepRadius = static_cast<int32_t>(m_blocksRadius) + 1;

        for (auto pIt = m_blocks.begin(); pIt != m_blocks.end(); ) {
            const SR_MATH_NS::IVector3 coord = pIt->first;
            if (WaterChebyshev(coord - center) <= keepRadius || IsNearEditBlock(coord)) {
                ++pIt;
                continue;
            }

            m_dirtyBlocks.erase(std::remove_if(m_dirtyBlocks.begin(), m_dirtyBlocks.end(), [&coord](const DirtyBlock& dirty) {
                return dirty.coord == coord;
            }), m_dirtyBlocks.end());

            /// Остальные выгружаемые блоки - не соседи блоков с правками в радиусе заливки: на неё не влияют
            if (pIt->second->isTouched) {
                m_isSurfaceBlocksDirty = true;
                m_isFloodDirty = true;
            }

            pIt = m_blocks.erase(pIt);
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

        const SR_MATH_NS::IVector3 origin = result.block * WaterBlock::SIZE;
        const bool wasTouched = pBlock->isTouched;

        pBlock->coord = result.block;
        pBlock->densityRevision = result.densityRevision;
        pBlock->version = ++m_nextVersion;
        pBlock->isTouched = result.pDensityOffsets && terrain.HasDensityOffsets(origin, origin + SR_MATH_NS::IVector3(WaterBlock::SIZE - 1));

        /// Блок с правками до новой заливки держит прежнюю: иначе вода мигает на каждую правку
        const bool keepsFlood = pBlock->isTouched && wasTouched;
        if (!keepsFlood) {
            pBlock->isFlooded = false;
            pBlock->hasSurface = false;
            pBlock->hasWater = false;
        }

        constexpr int32_t axis = SR_TERRAIN_DENSITY_QUERY_AXIS;

        for (int32_t z = 0; z < WaterBlock::SIZE; ++z) {
            for (int32_t y = 0; y < WaterBlock::SIZE; ++y) {
                for (int32_t x = 0; x < WaterBlock::SIZE; ++x) {
                    const int32_t queryIndex = (z * axis + y) * axis + x;
                    const int32_t index = WaterBlockIndex(x, y, z);

                    float_t depth = SR_WATER_NO_DEPTH;
                    bool isInside = false;
                    if (result.pValues) {
                        depth = result.pValues[queryIndex * WATER_VALUES_PER_POINT];
                        isInside = result.pValues[queryIndex * WATER_VALUES_PER_POINT + 1] > 0.5f;
                    }

                    const float_t density = result.pDensity[queryIndex];
                    const uint8_t potential = WaterCellFill(density, depth, isoLevel, voxelHeight);

                    /// Источник - вода, которая стоит здесь и без правок: по плотности до правок
                    bool isSource = isInside && potential > 0;
                    if (isSource && result.pDensityOffsets) {
                        isSource = WaterCellFill(density - result.pDensityOffsets[queryIndex], depth, isoLevel, voxelHeight) > 0;
                    }

                    pBlock->depth[index] = depth;
                    pBlock->potential[index] = potential;
                    pBlock->source[index] = isSource ? 1 : 0;
                    if (!keepsFlood) {
                        pBlock->fill[index] = (isSource && !pBlock->isTouched) ? potential : 0;
                        pBlock->hasWater = pBlock->hasWater || pBlock->fill[index] > 0;
                    }
                }
            }
        }

        /// Вода блока с правками - результат заливки, она зависит и от соседей
        if (pBlock->isTouched || wasTouched || IsNearEditBlock(result.block)) {
            m_isFloodDirty = true;
        }
        if (pBlock->isTouched || wasTouched) {
            m_isSurfaceBlocksDirty = true;
        }

        m_dirtyBlocks.erase(std::remove_if(m_dirtyBlocks.begin(), m_dirtyBlocks.end(), [&result](const DirtyBlock& dirty) {
            return dirty.coord == result.block && result.densityRevision >= dirty.densityRevision;
        }), m_dirtyBlocks.end());
    }

    /// ------------------------------------------ заливка ------------------------------------------

    void WaterSystem::UpdateFlood(const Terrain& terrain) {
        /// Без соседа нет семян с его стороны: заливка без него на время осушила бы связанную с водоёмом воду
        if (!m_isFloodDirty || !IsFloodReady(terrain)) {
            return;
        }

        m_isFloodDirty = false;
        Flood(terrain);
    }

    bool WaterSystem::IsBlockAvailable(const Terrain& terrain, const SR_MATH_NS::IVector3& coord) const {
        if (FindBlock(coord)) {
            return true;
        }
        if (m_queries.IsPending(coord)) {
            return false;
        }

        /// Вне оболочки террейна блок не запрашивается и не придёт
        return !terrain.IsVolumeIntersects(SR_MATH_NS::AABB(
            GetPointPosition(terrain, coord * WaterBlock::SIZE),
            GetPointPosition(terrain, coord * WaterBlock::SIZE + SR_MATH_NS::IVector3(WaterBlock::SIZE))
        ));
    }

    bool WaterSystem::IsFloodReady(const Terrain& terrain) const {
        for (auto&& coord : m_editBlocks) {
            if (!IsBlockAvailable(terrain, coord)) {
                return false;
            }
            for (auto&& direction : WATER_DIRECTIONS) {
                if (!IsBlockAvailable(terrain, coord + direction)) {
                    return false;
                }
            }
        }
        return true;
    }

    bool WaterSystem::FloodTo(WaterBlock& block, int32_t index) {
        if (block.fill[index] > 0 || block.potential[index] == 0) {
            return false;
        }

        block.fill[index] = block.potential[index];
        m_floodQueue.emplace_back(FloodPoint { &block, index });
        return true;
    }

    void WaterSystem::Flood(const Terrain& terrain) {
        SR_TRACY_ZONE;

        m_floodQueue.clear();

        for (auto&& [coord, pBlock] : m_blocks) {
            if (pBlock->isTouched) {
                pBlock->fill.fill(0);
            }
        }

        constexpr int32_t last = WaterBlock::SIZE - 1;

        for (auto&& [coord, pBlock] : m_blocks) {
            if (!pBlock->isTouched) {
                continue;
            }

            for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
                if (pBlock->source[index] != 0) {
                    FloodTo(*pBlock, index);
                }
            }

            for (int32_t direction = 0; direction < static_cast<int32_t>(WATER_DIRECTIONS.size()); ++direction) {
                const WaterBlock* pNeighbour = FindBlock(coord + WATER_DIRECTIONS[direction]);
                if (!pNeighbour || pNeighbour->isTouched) {
                    continue;
                }

                const int32_t faceAxis = direction / 2;
                const bool isPositive = direction % 2 == 0;

                for (int32_t b = 0; b < WaterBlock::SIZE; ++b) {
                    for (int32_t a = 0; a < WaterBlock::SIZE; ++a) {
                        const int32_t own = isPositive ? last : 0;
                        const int32_t other = isPositive ? 0 : last;

                        int32_t ownIndex = 0;
                        int32_t otherIndex = 0;
                        if (faceAxis == 0) {
                            ownIndex = WaterBlockIndex(own, a, b);
                            otherIndex = WaterBlockIndex(other, a, b);
                        }
                        else if (faceAxis == 1) {
                            ownIndex = WaterBlockIndex(a, own, b);
                            otherIndex = WaterBlockIndex(a, other, b);
                        }
                        else {
                            ownIndex = WaterBlockIndex(a, b, own);
                            otherIndex = WaterBlockIndex(a, b, other);
                        }

                        if (pNeighbour->fill[otherIndex] > 0) {
                            FloodTo(*pBlock, ownIndex);
                        }
                    }
                }
            }
        }

        for (uint64_t head = 0; head < m_floodQueue.size(); ++head) {
            const FloodPoint point = m_floodQueue[head];
            WaterBlock& block = *point.pBlock;

            const int32_t x = point.index % WaterBlock::SIZE;
            const int32_t y = (point.index / WaterBlock::SIZE) % WaterBlock::SIZE;
            const int32_t z = point.index / (WaterBlock::SIZE * WaterBlock::SIZE);

            for (auto&& direction : WATER_DIRECTIONS) {
                SR_MATH_NS::IVector3 next(x + direction.x, y + direction.y, z + direction.z);
                WaterBlock* pTarget = &block;

                if (next.x < 0 || next.x > last || next.y < 0 || next.y > last || next.z < 0 || next.z > last) {
                    pTarget = FindMutableBlock(block.coord + direction);
                    if (!pTarget || !pTarget->isTouched) {
                        continue;
                    }
                    next = next - direction * WaterBlock::SIZE;
                }

                FloodTo(*pTarget, WaterBlockIndex(next.x, next.y, next.z));
            }
        }

        for (auto&& [coord, pBlock] : m_blocks) {
            if (!pBlock->isTouched) {
                continue;
            }

            pBlock->hasWater = false;
            for (int32_t index = 0; index < WaterBlock::VOLUME && !pBlock->hasWater; ++index) {
                pBlock->hasWater = pBlock->fill[index] > 0;
            }
            pBlock->version = ++m_nextVersion;
            pBlock->isFlooded = true;
            BuildSurfaceColumns(terrain, *pBlock);
        }

        m_floodQueue.clear();
        m_isSurfaceBlocksDirty = true;
    }

    /// ------------------------------------------ запросы ------------------------------------------

    float_t WaterSystem::GetLocalDepth(const Terrain& terrain, const SR_MATH_NS::FVector3& local) const {
        const SR_MATH_NS::IVector3 point = GetNearestPoint(terrain, local);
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
        const SR_MATH_NS::FVector3 up = terrain.GetLocalUpDirection(local);
        return depth + (GetPointPosition(terrain, point) - local).Dot(up);
    }

    float_t WaterSystem::GetLocalFill(const Terrain& terrain, const SR_MATH_NS::FVector3& local) const {
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        if (!pChunkGenerator) {
            return 0.f;
        }

        const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator->GetVoxelSize();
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

    float_t WaterSystem::GetDepthAt(const SR_MATH_NS::FVector3& position) const {
        Terrain* pTerrain = GetTerrain();
        if (!pTerrain) {
            return SR_WATER_NO_DEPTH;
        }
        return GetLocalDepth(*pTerrain, pTerrain->ToTerrainSpace(position));
    }

    float_t WaterSystem::GetFillAt(const SR_MATH_NS::FVector3& position) const {
        Terrain* pTerrain = GetTerrain();
        if (!pTerrain) {
            return 0.f;
        }
        return GetLocalFill(*pTerrain, pTerrain->ToTerrainSpace(position));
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

    void WaterSystem::BuildSurfaceColumns(const Terrain& terrain, WaterBlock& block) const {
        int32_t& axis = block.surfaceAxis;
        auto&& words = block.surfaceWords;
        block.hasSurface = false;

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        const float_t voxelHeight = pChunkGenerator ? std::max(pChunkGenerator->GetVoxelSize().y, 0.001f) : 1.f;

        const SR_MATH_NS::IVector3 origin = block.coord * WaterBlock::SIZE;
        const SR_MATH_NS::FVector3 up = terrain.GetLocalUpDirection(GetPointPosition(terrain, origin + SR_MATH_NS::IVector3(WaterBlock::SIZE / 2)));

        /// Столбец - точки вдоль оси, ближайшей к "вверх": поверхность водоёма пересекает каждый столбец блока не больше раза
        axis = 0;
        for (int32_t i = 1; i < 3; ++i) {
            if (std::abs(WaterAxisValue(up, i)) > std::abs(WaterAxisValue(up, axis))) {
                axis = i;
            }
        }
        const bool isAscending = WaterAxisValue(up, axis) > 0.f;

        /// -1 - у поверхности грунт или поверхность не в этом блоке, 0 - сухо, 1 - вода
        std::array<int8_t, WaterBlock::SIZE * WaterBlock::SIZE> states = { };
        bool hasState = false;

        for (int32_t v = 0; v < WaterBlock::SIZE; ++v) {
            for (int32_t u = 0; u < WaterBlock::SIZE; ++u) {
                int8_t state = -1;

                for (int32_t step = 0; step < WaterBlock::SIZE; ++step) {
                    const int32_t k = isAscending ? step : WaterBlock::SIZE - 1 - step;
                    int32_t index = 0;
                    if (axis == 0) {
                        index = WaterBlockIndex(k, u, v);
                    }
                    else if (axis == 1) {
                        index = WaterBlockIndex(u, k, v);
                    }
                    else {
                        index = WaterBlockIndex(u, v, k);
                    }

                    const float_t depth = block.depth[index];
                    if (depth <= SR_WATER_NO_DEPTH * 0.5f) {
                        break;
                    }

                    /// Первая снизу точка не глубже вокселя - клетка у самой поверхности
                    if (depth >= 0.f && depth < voxelHeight) {
                        if (block.fill[index] > 0) {
                            state = 1;
                        }
                        else if (block.potential[index] > 0) {
                            state = 0;
                        }
                        break;
                    }
                }

                states[v * WaterBlock::SIZE + u] = state;
                hasState = hasState || state >= 0;
            }
        }

        if (!hasState) {
            return;
        }

        /// Столбец без своего состояния берёт воду соседа: поверхность над грунтом скрыта им самим, а у кромки
        /// выкопанного вода не должна обрываться раньше берега
        words.fill(0.f);
        for (int32_t v = 0; v < WaterBlock::SIZE; ++v) {
            for (int32_t u = 0; u < WaterBlock::SIZE; ++u) {
                const int32_t column = v * WaterBlock::SIZE + u;
                bool isWet = states[column] == 1;

                if (states[column] < 0) {
                    for (int32_t dv = -1; dv <= 1 && !isWet; ++dv) {
                        for (int32_t du = -1; du <= 1 && !isWet; ++du) {
                            const int32_t nu = u + du;
                            const int32_t nv = v + dv;
                            if (nu < 0 || nv < 0 || nu >= WaterBlock::SIZE || nv >= WaterBlock::SIZE) {
                                continue;
                            }
                            isWet = states[nv * WaterBlock::SIZE + nu] == 1;
                        }
                    }
                }

                if (isWet) {
                    /// 16 бит на float: целые до 2^24 представимы точно
                    words[column / 16] += static_cast<float_t>(1u << (column % 16));
                }
            }
        }

        block.hasSurface = true;
    }

    void WaterSystem::UpdateSurfaceBlocks(const Terrain& terrain, const SR_MATH_NS::IVector3& center) {
        if (center != m_surfaceBlocksCenter) {
            m_surfaceBlocksCenter = center;
            m_isSurfaceBlocksDirty = true;
        }

        if (!m_isSurfaceBlocksDirty || !m_surfaceObject) {
            return;
        }

        SR_TRACY_ZONE;

        m_isSurfaceBlocksDirty = false;

        auto&& globals = SR_GRAPH_NS::ShaderGlobals::Instance();
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        const float_t voxelSize = pChunkGenerator ? pChunkGenerator->GetVoxelSize().y : 1.f;

        /// Шейдер переводит точку в координаты террейна прибавлением центра сферы; плоский мир не поддержан
        if (terrain.GetShape() != TerrainShape::Sphere) {
            globals.SetVector(WATER_SURFACE_INFO_NAME, 0.f, voxelSize, 0.f, 0.f);
            m_surfaceBlocks.clear();
            return;
        }

        auto&& blocks = m_surfaceCandidates;
        blocks.clear();
        for (auto&& [coord, pBlock] : m_blocks) {
            if (pBlock->isTouched && pBlock->isFlooded && pBlock->hasSurface && WaterChebyshev(coord - center) <= static_cast<int32_t>(m_floodRadius)) {
                blocks.emplace_back(pBlock.Get());
            }
        }

        std::sort(blocks.begin(), blocks.end(), [&center](const WaterBlock* pLeft, const WaterBlock* pRight) {
            const int32_t left = WaterChebyshev(pLeft->coord - center);
            const int32_t right = WaterChebyshev(pRight->coord - center);
            if (left != right) {
                return left < right;
            }
            if (pLeft->coord.x != pRight->coord.x) {
                return pLeft->coord.x < pRight->coord.x;
            }
            if (pLeft->coord.y != pRight->coord.y) {
                return pLeft->coord.y < pRight->coord.y;
            }
            return pLeft->coord.z < pRight->coord.z;
        });

        const uint32_t count = std::min<uint32_t>(static_cast<uint32_t>(blocks.size()), SR_WATER_MAX_SURFACE_BLOCKS);

        bool isSame = count == m_surfaceBlocks.size();
        for (uint32_t i = 0; i < count && isSame; ++i) {
            isSame = blocks[i]->coord == m_surfaceBlocks[i].coord && blocks[i]->version == m_surfaceBlocks[i].version;
        }

        if (!isSame) {
            m_surfaceBlocks.clear();
            for (uint32_t i = 0; i < count; ++i) {
                const WaterBlock& block = *blocks[i];
                auto&& words = block.surfaceWords;

                globals.SetArrayElement(WATER_SURFACE_BLOCKS_NAME, i,
                    static_cast<float_t>(block.coord.x), static_cast<float_t>(block.coord.y), static_cast<float_t>(block.coord.z), static_cast<float_t>(block.surfaceAxis));
                for (uint32_t part = 0; part < 4; ++part) {
                    globals.SetArrayElement(WATER_SURFACE_COLUMNS_NAMES[part], i,
                        words[part * 4], words[part * 4 + 1], words[part * 4 + 2], words[part * 4 + 3]);
                }

                m_surfaceBlocks.emplace_back(SurfaceBlockKey { block.coord, block.version });
            }
        }

        const SR_MATH_NS::FVector3 sphereCenter = terrain.GetSphereCenter();
        globals.SetVector(WATER_SURFACE_ORIGIN_NAME, sphereCenter.x, sphereCenter.y, sphereCenter.z, 0.f);
        globals.SetVector(WATER_SURFACE_INFO_NAME, static_cast<float_t>(count), voxelSize, static_cast<float_t>(WaterBlock::SIZE), 0.f);
    }

    void WaterSystem::DestroySurface() {
        if (m_surfaceObject && !m_surfaceObject->IsDestroyed()) {
            m_surfaceObject->Destroy();
        }
        m_surfaceObject = nullptr;
        m_surfaceMesh = nullptr;
        m_surfaceMeshRadius = -1.f;
        m_appliedParameters.clear();
        m_surfaceBlocks.clear();
        m_isSurfaceBlocksDirty = true;
    }

    /// ------------------------------------------ под водой ------------------------------------------

    void WaterSystem::UpdateUnderwater(Terrain& terrain) {
        const SR_MATH_NS::FVector3 observer = terrain.GetObserver().position;
        const float_t depth = GetLocalDepth(terrain, observer);
        const bool isUnderwater = depth > 0.f && GetLocalFill(terrain, observer) > 0.f;

        SR_GRAPH_NS::ShaderGlobals::Instance().SetVector(WATER_CAMERA_NAME, isUnderwater ? 1.f : 0.f, isUnderwater ? depth : 0.f, 0.f, 0.f);

        if (m_underwaterMaterial.empty()) {
            DestroyVolume();
            m_isCameraUnderwater = isUnderwater;
            return;
        }

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (!pPool) {
            m_isCameraUnderwater = isUnderwater;
            return;
        }

        if (!m_volumeObject || m_volumeObject->IsDestroyed()) {
            pPool->SetChildrenTransient(true);
            m_volumeObject = pPool->CreateChild("Water Volume");
            if (!m_volumeObject) {
                return;
            }

            m_volumeMesh = m_volumeObject->AddComponent<SR_GTYPES_NS::ProceduralMesh>();
            if (!m_volumeMesh) {
                SR_ERROR("WaterSystem::UpdateUnderwater() : failed to add water volume mesh!");
                DestroyVolume();
                return;
            }

            m_volumeObject->SetLayer(m_underwaterLayer);
            m_volumeMesh->SetMaterial(m_underwaterMaterial);
            m_volumeMesh->SetCastShadows(false);
            m_volumeMesh->SetUseColorBuffer(false);
            BuildVolumeMesh();

            m_volumeObject->SetEnabled(isUnderwater);
        }
        else if (isUnderwater != m_isCameraUnderwater) {
            m_volumeObject->SetEnabled(isUnderwater);
        }

        m_isCameraUnderwater = isUnderwater;
        m_volumeObject->GetTransform()->SetTranslation(observer);
    }

    void WaterSystem::BuildVolumeMesh() {
        if (!m_volumeMesh) {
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

        m_volumeMesh->SetIndexedVertices(vertices);
        m_volumeMesh->SetIndices(indices.data(), indices.size());
    }

    void WaterSystem::DestroyVolume() {
        if (m_volumeObject && !m_volumeObject->IsDestroyed()) {
            m_volumeObject->Destroy();
        }
        m_volumeObject = nullptr;
        m_volumeMesh = nullptr;
    }
}

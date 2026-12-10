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

    static const SR_UTILS_NS::String WATER_SURFACE_LEVELS_NAME = "waterSurfaceLevels";

    /// Значений компьюта уровня воды на точку: глубина, признак водоёма и номер водоёма конечного объёма
    static constexpr uint32_t WATER_VALUES_PER_POINT = 3;
    /// Уровни водоёмов применяются к блокам не чаще (с) и при изменении не меньше (м): применение пересчитывает их воду
    static constexpr float_t WATER_LAKE_APPLY_INTERVAL = 0.25f;
    static constexpr float_t WATER_LAKE_MIN_DROP_CHANGE = 0.01f;
    /// Водоёмов с опущенным уровнем, которые знает шейдер поверхности (размер waterLakes)
    static constexpr uint32_t WATER_MAX_SURFACE_LAKES = 16;
    static const SR_UTILS_NS::String WATER_LAKES_NAME = "waterLakes";
    static const SR_UTILS_NS::String WATER_LAKES_INFO_NAME = "waterLakesInfo";
    /// Семена, уровни которых ближе, - один водоём (м)
    static constexpr float_t WATER_LEVEL_TOLERANCE = 0.05f;
    /// Заполненность точки (из 255), с которой столбец у поверхности считается мокрым: тонкая плёнка воды мигала бы
    static constexpr uint8_t WATER_SURFACE_MIN_FILL = 6;
    /// Выше поверхности ближе этого (м) камера включает толщу воды: ближняя плоскость может быть под водой
    static constexpr float_t WATER_CAMERA_SURFACE_MARGIN = 0.5f;
    /// Меши блоков перестраиваются не чаще (с), между постройками вершины идут от прежнего положения к новому
    static constexpr float_t WATER_MESH_REBUILD_INTERVAL = 0.2f;
    static const SR_UTILS_NS::String WATER_MESH_BLEND_NAME = "waterMeshBlend";

    static_assert(WaterSimulationBlock::SIZE == WaterBlock::SIZE);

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

    /// Верх грунта в клетке точки по плотности - глубине под грунтом в вокселях от isoLevel (WaterBlock::ground)
    static uint8_t WaterQuantizeGround(float_t density, float_t isoLevel, float_t voxelHeight) {
        const float_t groundTop = (density - isoLevel) * voxelHeight;
        return static_cast<uint8_t>(std::clamp(groundTop / voxelHeight + 0.5f, 0.f, 1.f) * 255.f + 0.5f);
    }

    /// Высота верха грунта в клетке над точкой высотой height
    static float_t WaterGroundTop(uint8_t ground, float_t height, float_t voxelHeight) {
        return height + (static_cast<float_t>(ground) / 255.f - 0.5f) * voxelHeight;
    }

    /// Доля клетки высотой в воксель (точка - её центр) между грунтом и поверхностью воды на глубине depth над точкой (м).
    /// На мелководье центр клетки бывает в грунте, а вода в ней есть
    static uint8_t WaterCellFill(uint8_t ground, float_t depth, float_t voxelHeight) {
        const float_t waterTop = std::min(depth, voxelHeight * 0.5f);
        const float_t waterBottom = (static_cast<float_t>(ground) / 255.f - 0.5f) * voxelHeight;
        const float_t fill = std::clamp((waterTop - waterBottom) / voxelHeight, 0.f, 1.f);
        return static_cast<uint8_t>(fill * 255.f + 0.5f);
    }

    /// Высота точки в координатах террейна: на сфере - расстояние до центра, как радиус уровня в шейдере поверхности
    static float_t WaterHeight(const Terrain& terrain, const SR_MATH_NS::FVector3& local) {
        if (terrain.GetShape() == TerrainShape::Sphere) {
            return (local - terrain.GetSphereCenter()).Length();
        }
        return local.y;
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

    WaterSystem::~WaterSystem() {
        StopSimulationWorker();
    }

    void WaterSystem::Update(float_t dt) {
        SR_TRACY_ZONE;

        Super::Update(dt);

        Terrain* pTerrain = GetTerrain();
        if (!pTerrain) {
            return;
        }

        if (m_isTickInFlight) {
            if (!IsSimulationTickDone()) {
                /// Тик ещё читает блоки воды: в этом кадре они только рисуются
                m_simulationTime = std::min(m_simulationTime + dt, GetSimulationStep());
                m_meshJobTime = std::min(m_meshJobTime + dt, WATER_MESH_REBUILD_INTERVAL);

                const SR_MATH_NS::IVector3 center = GetBlockOf(GetNearestPoint(*pTerrain, pTerrain->GetObserver().position));
                UpdateMeshBlend(dt);
                UpdateSurface(*pTerrain);
                UpdateSurfaceBlocks(*pTerrain, center);
                UpdateUnderwater(*pTerrain);
                return;
            }

            FinishSimulationTick(*pTerrain);
        }

        m_queries.SetValuesShader(m_waterShader);
        m_queries.SetValuesPerPoint(WATER_VALUES_PER_POINT);
        m_queries.SetMaxInFlight(m_maxQueriesInFlight);

        const SR_MATH_NS::IVector3 center = GetBlockOf(GetNearestPoint(*pTerrain, pTerrain->GetObserver().position));

        m_queries.Update([this, pTerrain, &center](const TerrainDensityQueryResult& result) {
            SurveyQueryResult(*pTerrain, result);
            /// Блок только для обмера водоёма в блоки воды не попадает
            if (FindBlock(result.block) || IsBlockWanted(result.block, center)) {
                ApplyQueryResult(*pTerrain, result);
            }
        });

        UpdateDensityChanges(*pTerrain);

        CollectEditBlocks(*pTerrain, center);
        ReleaseFarBlocks(center);
        RequestBlocks(*pTerrain, center);
        UpdateLakes(*pTerrain, dt);

        UpdateFlood(*pTerrain);

        const bool isTick = UpdateSimulation(*pTerrain, dt);
        const bool isMeshes = CollectMeshJobs(*pTerrain, dt);
        if (isTick || isMeshes) {
            StartSimulationTick(isTick, isMeshes);
        }

        UpdateMeshBlend(dt);
        UpdateSurface(*pTerrain);
        UpdateSurfaceBlocks(*pTerrain, center);
        UpdateUnderwater(*pTerrain);
    }

    void WaterSystem::OnDisable() {
        StopSimulationWorker();
        m_queries.Shutdown();
        m_simulation.Clear();
        m_lakes.Clear();
        UpdateLakeShaderGlobals();
        DestroyMeshes();
        m_blocks.clear();
        m_dirtyBlocks.clear();
        m_editBlocks.clear();
        DestroySurface();
        DestroyVolume();
        Super::OnDisable();
    }

    void WaterSystem::OnDestroy() {
        StopSimulationWorker();
        m_queries.Shutdown();
        m_simulation.Clear();
        DestroyMeshes();
        DestroySurface();
        DestroyVolume();
        Super::OnDestroy();
    }

    void WaterSystem::UpdateDensityChanges(Terrain& terrain) {
        const uint64_t revision = terrain.GetDensityRevision();
        if (revision == m_densityRevision) {
            return;
        }

        auto&& markDirty = [this, revision](const SR_MATH_NS::IVector3& coord) {
            auto&& pIt = std::find_if(m_dirtyBlocks.begin(), m_dirtyBlocks.end(), [&coord](const DirtyBlock& dirty) {
                return dirty.coord == coord;
            });
            if (pIt != m_dirtyBlocks.end()) {
                pIt->densityRevision = revision;
            }
            else {
                m_dirtyBlocks.emplace_back(DirtyBlock { coord, revision });
            }
        };

        const bool isComplete = terrain.ForEachDensityChangeSince(m_densityRevision, [&](const SR_MATH_NS::AABB& bounds) {
            const SR_MATH_NS::IVector3 minBlock = GetBlockOf(GetNearestPoint(terrain, bounds.min) - SR_MATH_NS::IVector3(1));
            const SR_MATH_NS::IVector3 maxBlock = GetBlockOf(GetNearestPoint(terrain, bounds.max) + SR_MATH_NS::IVector3(1));

            /// Одна область на все деформации кадра бывает в миллионы блоков: тогда дешевле перебрать загруженные
            const double_t volume = (static_cast<double_t>(maxBlock.x) - minBlock.x + 1.0) *
                (static_cast<double_t>(maxBlock.y) - minBlock.y + 1.0) *
                (static_cast<double_t>(maxBlock.z) - minBlock.z + 1.0);

            if (volume > static_cast<double_t>(m_blocks.size())) {
                for (auto&& [coord, pBlock] : m_blocks) {
                    if (coord.x >= minBlock.x && coord.x <= maxBlock.x && coord.y >= minBlock.y && coord.y <= maxBlock.y &&
                        coord.z >= minBlock.z && coord.z <= maxBlock.z
                    ) {
                        markDirty(coord);
                    }
                }
                return;
            }

            for (int32_t z = minBlock.z; z <= maxBlock.z; ++z) {
                for (int32_t y = minBlock.y; y <= maxBlock.y; ++y) {
                    for (int32_t x = minBlock.x; x <= maxBlock.x; ++x) {
                        const SR_MATH_NS::IVector3 coord(x, y, z);
                        if (FindBlock(coord)) {
                            markDirty(coord);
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

        /// Незагруженный сосед для симуляции - стена: вода в него не течёт и его не будит
        for (auto&& [coord, pBlock] : m_simulation.GetBlocks()) {
            for (auto&& direction : WATER_DIRECTIONS) {
                if (!RequestBlock(terrain, coord + direction)) {
                    return;
                }
            }
        }
    }

    bool WaterSystem::IsNearSimulatedBlock(const SR_MATH_NS::IVector3& coord) const {
        for (auto&& direction : WATER_DIRECTIONS) {
            const WaterBlock* pNeighbour = FindBlock(coord + direction);
            if (m_simulation.FindBlock(coord + direction) || (pNeighbour && pNeighbour->isSimulated)) {
                return true;
            }
        }
        return false;
    }

    bool WaterSystem::IsBlockWanted(const SR_MATH_NS::IVector3& coord, const SR_MATH_NS::IVector3& center) const {
        /// С запасом в блок: наблюдатель на границе блоков не перезапрашивает их на каждом шаге
        const int32_t keepRadius = static_cast<int32_t>(m_blocksRadius) + 1;

        /// Вода симуляции нигде больше не хранится: выгрузка блока с ней её бы стёрла. Сосед без своей заливки после
        /// перезагрузки на время пуст и стал бы для симуляции стоком
        const WaterBlock* pBlock = FindBlock(coord);
        return WaterChebyshev(coord - center) <= keepRadius || IsNearEditBlock(coord) || (pBlock && pBlock->isSimulated) || IsNearSimulatedBlock(coord);
    }

    void WaterSystem::ReleaseFarBlocks(const SR_MATH_NS::IVector3& center) {
        for (auto pIt = m_blocks.begin(); pIt != m_blocks.end(); ) {
            const SR_MATH_NS::IVector3 coord = pIt->first;
            if (IsBlockWanted(coord, center)) {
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

        constexpr int32_t axis = SR_TERRAIN_DENSITY_QUERY_AXIS;

        auto&& pBlock = m_blocks[result.block];

        /// Загруженный блок запрашивается снова после изменения плотности рядом с ним или всего террейна
        const bool isDensityChange = static_cast<bool>(pBlock);
        bool isGroundChanged = false;
        if (pBlock) {
            for (int32_t index = 0; index < WaterBlock::VOLUME && !isGroundChanged; ++index) {
                const int32_t x = index % WaterBlock::SIZE;
                const int32_t y = (index / WaterBlock::SIZE) % WaterBlock::SIZE;
                const int32_t z = index / (WaterBlock::SIZE * WaterBlock::SIZE);
                const float_t density = result.pDensity[(z * axis + y) * axis + x];
                isGroundChanged = WaterQuantizeGround(density, isoLevel, voxelHeight) != pBlock->ground[index];
            }
        }
        else {
            pBlock = SR_UTILS_NS::RawPointerHolder<WaterBlock>(new WaterBlock());
        }

        const SR_MATH_NS::IVector3 origin = result.block * WaterBlock::SIZE;
        const bool wasTouched = pBlock->isTouched;

        pBlock->coord = result.block;
        pBlock->densityRevision = result.densityRevision;
        pBlock->version = ++m_nextVersion;
        pBlock->isTouched = result.pDensityOffsets && terrain.HasDensityOffsets(origin, origin + SR_MATH_NS::IVector3(WaterBlock::SIZE - 1));

        /// Вода изменённого блока не пересчитывается заливкой, а течёт в симуляции от прежней
        /// Блок с правками без симуляции держит воду заливки, а она для симуляции - не резервуар. Рядом с симуляцией заливка
        /// разошлась бы с ней: вода туда приходит симуляцией
        const bool isTouchedNearSimulation = pBlock->isTouched && (isDensityChange || IsNearSimulatedBlock(result.block));
        const bool isSimulated = m_simulate && (pBlock->isSimulated || isGroundChanged || isTouchedNearSimulation);

        /// Блок с правками до новой заливки держит прежнюю: иначе вода мигает на каждую правку
        const bool keepsFlood = (pBlock->isTouched && wasTouched) || isSimulated;
        if (!keepsFlood) {
            pBlock->isFlooded = false;
            pBlock->hasSurface = false;
            pBlock->hasWater = false;
            pBlock->surfaceLevel = 0.f;
        }

        pBlock->hasZoneWater = false;
        pBlock->lakeId = 0;

        for (int32_t z = 0; z < WaterBlock::SIZE; ++z) {
            for (int32_t y = 0; y < WaterBlock::SIZE; ++y) {
                for (int32_t x = 0; x < WaterBlock::SIZE; ++x) {
                    const int32_t queryIndex = (z * axis + y) * axis + x;
                    const int32_t index = WaterBlockIndex(x, y, z);

                    float_t depth = SR_WATER_NO_DEPTH;
                    bool isInside = false;
                    uint32_t lake = 0;
                    if (result.pValues) {
                        depth = result.pValues[queryIndex * WATER_VALUES_PER_POINT];
                        isInside = result.pValues[queryIndex * WATER_VALUES_PER_POINT + 1] > 0.5f;
                        lake = static_cast<uint32_t>(std::max(result.pValues[queryIndex * WATER_VALUES_PER_POINT + 2], 0.f) + 0.5f);
                    }

                    /// Шейдер даёт исходный уровень водоёма, а он уже мог обмелеть
                    if (lake != 0 && depth > SR_WATER_NO_DEPTH * 0.5f) {
                        depth -= GetLakeDrop(lake);
                        pBlock->lakeId = lake;
                    }

                    const float_t density = result.pDensity[queryIndex];
                    const uint8_t ground = WaterQuantizeGround(density, isoLevel, voxelHeight);
                    uint8_t originalGround = ground;
                    if (result.pDensityOffsets) {
                        originalGround = WaterQuantizeGround(density - result.pDensityOffsets[queryIndex], isoLevel, voxelHeight);
                    }

                    pBlock->depth[index] = depth;
                    pBlock->ground[index] = ground;
                    pBlock->originalGround[index] = originalGround;
                    pBlock->height[index] = WaterHeight(terrain, GetPointPosition(terrain, origin + SR_MATH_NS::IVector3(x, y, z)));
                    pBlock->lake[index] = lake;
                    pBlock->inside[index] = isInside ? 1 : 0;
                    UpdatePointWater(*pBlock, index, voxelHeight, keepsFlood);
                }
            }
        }

        if (isSimulated) {
            pBlock->isSimulated = true;
            pBlock->isFlooded = true;
            ActivateSimulationBlock(*pBlock);
            m_isSurfaceBlocksDirty = true;
        }
        /// Вода блока с правками - результат заливки, она зависит и от соседей
        else if (pBlock->isTouched || wasTouched || IsNearEditBlock(result.block)) {
            m_isFloodDirty = true;
        }

        if (pBlock->isTouched || wasTouched) {
            m_isSurfaceBlocksDirty = true;
        }

        m_dirtyBlocks.erase(std::remove_if(m_dirtyBlocks.begin(), m_dirtyBlocks.end(), [&result](const DirtyBlock& dirty) {
            return dirty.coord == result.block && result.densityRevision >= dirty.densityRevision;
        }), m_dirtyBlocks.end());

        /// Граница симуляции у этого блока могла смениться: незагруженный блок для неё - стена
        m_simulation.WakeAround(result.block);
    }

    void WaterSystem::UpdatePointWater(WaterBlock& block, int32_t index, float_t voxelHeight, bool keepsFlood) const {
        const float_t depth = block.depth[index];
        const bool isInside = block.inside[index] != 0;
        const uint8_t potential = WaterCellFill(block.ground[index], depth, voxelHeight);

        /// Источник - вода, которая стоит здесь и без правок: по плотности до правок
        const bool isSource = isInside && potential > 0 && WaterCellFill(block.originalGround[index], depth, voxelHeight) > 0;

        block.hasZoneWater = block.hasZoneWater || (isInside && potential > 0);
        block.source[index] = isSource ? 1 : 0;

        if (!keepsFlood) {
            block.fill[index] = (isSource && !block.isTouched) ? potential : 0;
            block.level[index] = depth > SR_WATER_NO_DEPTH * 0.5f ? block.height[index] + depth : 0.f;
            block.hasWater = block.hasWater || block.fill[index] > 0;
        }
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

    bool WaterSystem::FloodTo(WaterBlock& block, int32_t index, float_t level, float_t voxelHeight) {
        if (block.fill[index] > 0) {
            return false;
        }

        const uint8_t fill = WaterCellFill(block.ground[index], level - block.height[index], voxelHeight);
        if (fill == 0) {
            return false;
        }

        block.fill[index] = fill;
        block.level[index] = level;
        block.floodGroup[index] = m_floodGroup;
        m_floodQueue.emplace_back(FloodPoint { &block, index });
        return true;
    }

    float_t WaterSystem::GetFloodOutlet(const WaterBlock& block, int32_t index, float_t level, float_t voxelHeight) const {
        /// Вода заливки для симуляции - резервуар: сток в блок симуляции опустошил бы её, пока симуляция его наполняет
        if (block.isSimulated) {
            return level;
        }

        const float_t height = block.height[index];

        if (block.fill[index] > 0 || block.source[index] != 0) {
            const float_t waterLevel = block.fill[index] > 0 ? block.level[index] : height + block.depth[index];
            return waterLevel < level - WATER_LEVEL_TOLERANCE ? waterLevel : level;
        }

        if (WaterCellFill(block.ground[index], level - height, voxelHeight) == 0) {
            return level;
        }

        /// Пустота здесь была и без правок: вода растекалась бы дальше по рельефу
        if (WaterCellFill(block.originalGround[index], level - height, voxelHeight) > 0) {
            return std::min(level, WaterGroundTop(block.originalGround[index], height, voxelHeight));
        }

        return level;
    }

    void WaterSystem::AddFloodSeed(WaterBlock& block, int32_t index, float_t level, bool isSource) {
        m_floodSeeds.emplace_back(FloodSeed { &block, index, level, isSource });

        for (auto&& existing : m_floodLevels) {
            if (std::abs(existing - level) <= WATER_LEVEL_TOLERANCE) {
                return;
            }
        }
        m_floodLevels.emplace_back(level);
    }

    WaterBlock* WaterSystem::FindNeighbourPoint(WaterBlock& block, int32_t index, const SR_MATH_NS::IVector3& direction, int32_t& neighbourIndex) {
        constexpr int32_t last = WaterBlock::SIZE - 1;

        SR_MATH_NS::IVector3 next(
            index % WaterBlock::SIZE + direction.x,
            (index / WaterBlock::SIZE) % WaterBlock::SIZE + direction.y,
            index / (WaterBlock::SIZE * WaterBlock::SIZE) + direction.z
        );
        WaterBlock* pTarget = &block;

        if (next.x < 0 || next.x > last || next.y < 0 || next.y > last || next.z < 0 || next.z > last) {
            pTarget = FindMutableBlock(block.coord + direction);
            if (!pTarget) {
                return nullptr;
            }
            next = next - direction * WaterBlock::SIZE;
        }

        neighbourIndex = WaterBlockIndex(next.x, next.y, next.z);
        return pTarget;
    }

    void WaterSystem::FloodLevel(float_t sourceLevel, float_t voxelHeight) {
        ++m_floodGroup;

        const uint64_t start = m_floodQueue.size();
        m_spillHeap.clear();

        for (auto&& seed : m_floodSeeds) {
            if (std::abs(seed.level - sourceLevel) <= WATER_LEVEL_TOLERANCE) {
                FloodTo(*seed.pBlock, seed.index, seed.isSource ? seed.level : sourceLevel, voxelHeight);
            }
        }

        for (uint64_t head = start; head < m_floodQueue.size(); ++head) {
            const FloodPoint point = m_floodQueue[head];

            for (auto&& direction : WATER_DIRECTIONS) {
                int32_t index = 0;
                WaterBlock* pTarget = FindNeighbourPoint(*point.pBlock, point.index, direction, index);
                if (!pTarget) {
                    continue;
                }

                if (pTarget->isTouched && !pTarget->isSimulated && pTarget->source[index] == 0 && pTarget->fill[index] == 0 &&
                    WaterCellFill(pTarget->originalGround[index], sourceLevel - pTarget->height[index], voxelHeight) == 0
                ) {
                    FloodTo(*pTarget, index, sourceLevel, voxelHeight);
                    continue;
                }

                const float_t outlet = GetFloodOutlet(*pTarget, index, sourceLevel, voxelHeight);
                if (outlet < sourceLevel) {
                    const float_t floor = WaterGroundTop(point.pBlock->ground[point.index], point.pBlock->height[point.index], voxelHeight);
                    m_spillHeap.emplace_back(SpillPoint { point, std::max(outlet, floor) });
                }
            }
        }

        if (m_spillHeap.empty()) {
            return;
        }

        /// Вода в точке стоит не выше уровня, на котором она утекает в сток: наименьший по путям до стока наибольший
        /// уровень дна на пути
        for (uint64_t i = start; i < m_floodQueue.size(); ++i) {
            m_floodQueue[i].pBlock->level[m_floodQueue[i].index] = std::numeric_limits<float_t>::max();
        }

        auto&& isHigher = [](const SpillPoint& left, const SpillPoint& right) {
            return left.level > right.level;
        };

        for (auto&& spill : m_spillHeap) {
            float_t& level = spill.point.pBlock->level[spill.point.index];
            level = std::min(level, spill.level);
        }
        std::make_heap(m_spillHeap.begin(), m_spillHeap.end(), isHigher);

        while (!m_spillHeap.empty()) {
            std::pop_heap(m_spillHeap.begin(), m_spillHeap.end(), isHigher);
            const SpillPoint spill = m_spillHeap.back();
            m_spillHeap.pop_back();

            if (spill.level > spill.point.pBlock->level[spill.point.index]) {
                continue;
            }

            for (auto&& direction : WATER_DIRECTIONS) {
                int32_t index = 0;
                WaterBlock* pTarget = FindNeighbourPoint(*spill.point.pBlock, spill.point.index, direction, index);
                if (!pTarget || pTarget->floodGroup[index] != m_floodGroup || pTarget->fill[index] == 0) {
                    continue;
                }

                const float_t level = std::max(spill.level, WaterGroundTop(pTarget->ground[index], pTarget->height[index], voxelHeight));
                if (level < pTarget->level[index]) {
                    pTarget->level[index] = level;
                    m_spillHeap.emplace_back(SpillPoint { FloodPoint { pTarget, index }, level });
                    std::push_heap(m_spillHeap.begin(), m_spillHeap.end(), isHigher);
                }
            }
        }

        for (uint64_t i = start; i < m_floodQueue.size(); ++i) {
            WaterBlock& block = *m_floodQueue[i].pBlock;
            const int32_t index = m_floodQueue[i].index;

            if (block.source[index] != 0) {
                block.level[index] = block.height[index] + block.depth[index];
                continue;
            }

            const float_t level = std::min(sourceLevel, block.level[index]);
            block.fill[index] = WaterCellFill(block.ground[index], level - block.height[index], voxelHeight);
            block.level[index] = level;
        }
    }

    void WaterSystem::Flood(const Terrain& terrain) {
        SR_TRACY_ZONE;

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        const float_t voxelHeight = pChunkGenerator ? std::max(pChunkGenerator->GetVoxelSize().y, 0.001f) : 1.f;

        m_floodQueue.clear();
        m_floodSeeds.clear();
        m_floodLevels.clear();
        m_floodGroup = 0;

        for (auto&& [coord, pBlock] : m_blocks) {
            if (pBlock->isTouched && !pBlock->isSimulated) {
                pBlock->fill.fill(0);
                pBlock->floodGroup.fill(0);
            }
        }

        constexpr int32_t last = WaterBlock::SIZE - 1;

        for (auto&& [coord, pBlock] : m_blocks) {
            if (!pBlock->isTouched || pBlock->isSimulated) {
                continue;
            }

            for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
                if (pBlock->source[index] != 0) {
                    AddFloodSeed(*pBlock, index, pBlock->height[index] + pBlock->depth[index], true);
                }
            }

            for (int32_t direction = 0; direction < static_cast<int32_t>(WATER_DIRECTIONS.size()); ++direction) {
                const WaterBlock* pNeighbour = FindBlock(coord + WATER_DIRECTIONS[direction]);
                if (!pNeighbour || (pNeighbour->isTouched && !pNeighbour->isSimulated)) {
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
                            AddFloodSeed(*pBlock, ownIndex, pNeighbour->level[otherIndex], false);
                        }
                    }
                }
            }
        }

        /// Выше уровень - раньше: точку, до которой доходят два водоёма, занимает более высокий
        std::sort(m_floodLevels.begin(), m_floodLevels.end(), [](float_t left, float_t right) {
            return left > right;
        });
        for (auto&& level : m_floodLevels) {
            FloodLevel(level, voxelHeight);
        }

        for (auto&& [coord, pBlock] : m_blocks) {
            if (!pBlock->isTouched || pBlock->isSimulated) {
                continue;
            }

            pBlock->hasWater = false;
            pBlock->surfaceLevel = 0.f;
            for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
                if (pBlock->fill[index] > 0) {
                    pBlock->hasWater = true;
                    pBlock->surfaceLevel = std::max(pBlock->surfaceLevel, pBlock->level[index]);
                }
            }
            pBlock->version = ++m_nextVersion;
            pBlock->isFlooded = true;
            BuildSurfaceColumns(terrain, *pBlock);

            /// Вода заливки - резервуар для соседней симуляции, до заливки блок для неё - стена
            m_simulation.WakeAround(coord);
        }

        m_floodQueue.clear();
        m_isSurfaceBlocksDirty = true;
    }

    /// ------------------------------------------ симуляция ------------------------------------------

    float_t WaterSystem::GetPointMass(const WaterBlock& block, int32_t index) const {
        if (auto&& pMass = block.sleepingMass.Get()) {
            return static_cast<float_t>((*pMass)[index]) / static_cast<float_t>(WaterSimulation::UNIT);
        }

        if (block.fill[index] == 0) {
            return 0.f;
        }

        const float_t level = block.source[index] != 0 ? block.height[index] + block.depth[index] : block.level[index];
        return m_simulation.GetMassForLevel(block.height[index], static_cast<float_t>(block.ground[index]) / 255.f, level);
    }

    void WaterSystem::ActivateSimulationBlock(WaterBlock& block) {
        const bool isNew = !m_simulation.FindBlock(block.coord);
        auto&& simulationBlock = m_simulation.Activate(block.coord);

        for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
            simulationBlock.height[index] = block.height[index];
            simulationBlock.ground[index] = static_cast<float_t>(block.ground[index]) / 255.f;
            /// Вода водоёма - резервуар его уровня; водоём конечного объёма мелеет по обмену с ним (WaterLakes)
            simulationBlock.reservoirLevel[index] = block.source[index] != 0 ? block.height[index] + block.depth[index] : WaterSimulation::NO_RESERVOIR;
            simulationBlock.reservoirId[index] = block.lake[index];

            if (!isNew) {
                continue;
            }

            if (auto&& pMass = block.sleepingMass.Get()) {
                simulationBlock.mass[index] = (*pMass)[index];
            }
            else {
                simulationBlock.mass[index] = static_cast<int32_t>(GetPointMass(block, index) * static_cast<float_t>(WaterSimulation::UNIT));
            }
        }

        /// Пока блок в симуляции, его масса - там
        block.sleepingMass.Reset();
    }

    bool WaterSystem::GetSimulationBoundary(const SR_MATH_NS::IVector3& point, WaterSimulationBoundaryCell& cell) const {
        const SR_MATH_NS::IVector3 coord = GetBlockOf(point);
        const WaterBlock* pBlock = FindBlock(coord);
        if (!pBlock) {
            return false;
        }

        const SR_MATH_NS::IVector3 inBlock = point - coord * WaterBlock::SIZE;
        const int32_t index = WaterBlockIndex(inBlock.x, inBlock.y, inBlock.z);

        cell.height = pBlock->height[index];
        cell.ground = static_cast<float_t>(pBlock->ground[index]) / 255.f;
        cell.mass = GetPointMass(*pBlock, index);

        /// Резервуар - только вода водоёма. Заливка опускает уровень до утечки, ниже водоёма: резервуаром она поглощала бы
        /// воду без конца, а так поток в неё будит её блок
        const bool isSource = pBlock->source[index] != 0;
        cell.isReservoir = isSource;
        cell.reservoirLevel = pBlock->height[index] + pBlock->depth[index];
        cell.reservoirId = pBlock->lake[index];

        return true;
    }

    void WaterSystem::ApplySimulationBlock(const Terrain& terrain, WaterBlock& block, const WaterSimulationBlock& simulationBlock) {
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        const float_t voxelHeight = pChunkGenerator ? std::max(pChunkGenerator->GetVoxelSize().y, 0.001f) : 1.f;

        block.hasWater = false;
        block.surfaceLevel = 0.f;
        block.flow.fill(0);
        m_surfaceLevelSamples.clear();

        float_t highest = 0.f;

        /// Растекание за тик в долях объёма клетки - в скорость слоя воды клетки
        const float_t flowScale = voxelHeight * std::max(m_simulationRate, 1.f) * 127.f / SR_WATER_MAX_FLOW;

        for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
            const uint8_t fill = static_cast<uint8_t>(WaterSimulation::GetFill(simulationBlock, index) * 255.f + 0.5f);
            block.fill[index] = fill;
            if (fill == 0) {
                continue;
            }

            block.level[index] = m_simulation.GetPotential(simulationBlock, index);
            block.hasWater = true;

            /// Тонкий слой разгонялся бы делением на свою толщину до бесконечности
            const float_t* pFlux = &simulationBlock.flux[static_cast<uint64_t>(index) * 6];
            const float_t scale = flowScale / std::max(static_cast<float_t>(fill) / 255.f, 0.25f);
            for (int32_t axis = 0; axis < 3; ++axis) {
                const float_t value = (pFlux[axis * 2] - pFlux[axis * 2 + 1]) * scale;
                block.flow[static_cast<uint64_t>(index) * 3 + axis] = static_cast<int8_t>(std::clamp(value, -127.f, 127.f));
            }

            /// Давление поднимает потенциал выше клетки, а видимая поверхность - не выше её верха
            const float_t surface = std::min(block.level[index], block.height[index] + voxelHeight * 0.5f);
            highest = std::max(highest, surface);

            /// Поверхность воды проходит через неполные клетки
            if (fill >= WATER_SURFACE_MIN_FILL && fill < 255) {
                m_surfaceLevelSamples.emplace_back(surface);
            }
        }

        /// Шейдер поверхности знает один уровень на блок: берётся уровень большинства клеток с поверхностью, иначе
        /// падающая вода и всплески давления поднимали бы его над водой блока и она пропадала
        block.surfaceLevel = highest;
        if (!m_surfaceLevelSamples.empty()) {
            std::sort(m_surfaceLevelSamples.begin(), m_surfaceLevelSamples.end());

            const float_t window = voxelHeight * 0.25f;
            uint64_t bestStart = 0;
            uint64_t bestCount = 0;
            uint64_t end = 0;

            for (uint64_t start = 0; start < m_surfaceLevelSamples.size(); ++start) {
                while (end < m_surfaceLevelSamples.size() && m_surfaceLevelSamples[end] - m_surfaceLevelSamples[start] <= window) {
                    ++end;
                }
                if (end - start > bestCount) {
                    bestCount = end - start;
                    bestStart = start;
                }
            }

            block.surfaceLevel = m_surfaceLevelSamples[bestStart + bestCount / 2];
        }

        block.version = ++m_nextVersion;

        /// Воду блока рисует его меш: сетка колец в нём отбрасывается целиком
        if (!m_meshMaterial.empty()) {
            block.surfaceWords.fill(0.f);
            block.hasSurface = true;
        }
        else {
            BuildSurfaceColumns(terrain, block);
        }

        m_isSurfaceBlocksDirty = true;
    }

    bool WaterSystem::UpdateSimulation(Terrain& terrain, float_t dt) {
        if (!m_simulate) {
            if (!m_simulation.GetBlocks().empty()) {
                m_simulation.Clear();
            }
            m_simulationTime = 0.f;

            /// Вода блоков симуляции считается заново: генерацией и заливкой
            for (auto&& [coord, pBlock] : m_blocks) {
                if (pBlock->isSimulated) {
                    pBlock->isSimulated = false;
                    pBlock->sleepingMass.Reset();
                    m_dirtyBlocks.emplace_back(DirtyBlock { coord, m_densityRevision });
                }
            }
            return false;
        }

        if (m_simulation.GetBlocks().empty()) {
            m_simulationTime = 0.f;
            return false;
        }

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        m_simulation.SetVoxelHeight(pChunkGenerator ? pChunkGenerator->GetVoxelSize().y : 1.f);

        /// Тиков за Update не больше одного: при низкой частоте кадров симуляция замедляется, а не отнимает кадр
        const float_t step = GetSimulationStep();
        m_simulationTime = std::min(m_simulationTime + dt, step);
        if (m_simulationTime < step) {
            return false;
        }

        m_simulationTime -= step;
        return true;
    }

    float_t WaterSystem::GetSimulationStep() const {
        return 1.f / std::max(m_simulationRate, 1.f);
    }

    void WaterSystem::StartSimulationTick(bool isTick, bool isMeshes) {
        if (!m_simulationBoundary) {
            m_simulationBoundary = [this](const SR_MATH_NS::IVector3& point, WaterSimulationBoundaryCell& cell) {
                return GetSimulationBoundary(point, cell);
            };
        }

        m_isTickInFlight = true;
        m_isTickPending = isTick;
        m_isMeshJobPending = isMeshes;

    #ifdef SR_THREADS_ALLOWED
        if (!m_pSimulationWorker) {
            m_isStopSimulationWorker = false;
            if (!SR_HTYPES_NS::Thread::Factory::Instance().Create(m_pSimulationWorker, &WaterSystem::SimulationWorkerStep, this)) {
                SR_ERROR("WaterSystem::StartSimulationTick() : failed to create thread!");
                m_pSimulationWorker = nullptr;
            }
            else {
                m_pSimulationWorker->SetName("Water simulation");
            }
        }

        if (m_pSimulationWorker) {
            std::lock_guard lock(m_simulationMutex);
            m_isTickRequested = true;
            m_isTickDone = false;
            m_simulationCondition.notify_all();
            return;
        }
    #endif

        RunSimulationJob();

        std::lock_guard lock(m_simulationMutex);
        m_isTickDone = true;
    }

    void WaterSystem::RunSimulationJob() {
        if (m_isMeshJobPending) {
            BuildMeshJobs();
        }

        if (m_isTickPending) {
            SR_TRACY_ZONE_N("Water simulation tick");
            m_simulation.Tick(m_simulationBoundary);
        }
    }

    bool WaterSystem::IsSimulationTickDone() const {
        std::lock_guard lock(m_simulationMutex);
        return m_isTickDone;
    }

    void WaterSystem::WaitSimulationTick() const {
        if (!m_isTickInFlight) {
            return;
        }

        SR_TRACY_ZONE;

        std::unique_lock lock(m_simulationMutex);
        m_simulationCondition.wait(lock, [this]() {
            return m_isTickDone || !m_pSimulationWorker;
        });
    }

    void WaterSystem::FinishSimulationTick(Terrain& terrain) {
        if (!m_isTickInFlight) {
            return;
        }

        WaitSimulationTick();
        m_isTickInFlight = false;

        if (m_isMeshJobPending) {
            m_isMeshJobPending = false;
            ApplyMeshJobs(terrain);
        }

        if (m_isTickPending) {
            m_isTickPending = false;
            ApplySimulationTick(terrain);
        }
    }

    void WaterSystem::ApplySimulationTick(const Terrain& terrain) {
        SR_TRACY_ZONE;

        if (!m_simulation.GetReservoirExchange().empty()) {
            auto&& pChunkGenerator = terrain.GetChunkGenerator();
            const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator ? pChunkGenerator->GetVoxelSize() : SR_MATH_NS::FVector3(1.f);
            const double_t cellVolume = static_cast<double_t>(voxelSize.x) * voxelSize.y * voxelSize.z;

            for (auto&& [id, exchange] : m_simulation.GetReservoirExchange()) {
                auto&& lake = m_lakes.Touch(id, GetBlockOf(exchange.point));
                m_lakes.AddExchange(lake, static_cast<double_t>(exchange.mass) / static_cast<double_t>(WaterSimulation::UNIT) * cellVolume);
            }
        }

        for (auto&& [coord, pSimulationBlock] : m_simulation.GetBlocks()) {
            if (!pSimulationBlock->isChanged) {
                continue;
            }
            if (WaterBlock* pBlock = FindMutableBlock(coord)) {
                ApplySimulationBlock(terrain, *pBlock, *pSimulationBlock);
            }
        }

        for (auto&& coord : m_simulation.GetCalmBlocks()) {
            const WaterSimulationBlock* pSimulationBlock = m_simulation.FindBlock(coord);
            WaterBlock* pBlock = FindMutableBlock(coord);
            if (pSimulationBlock && pBlock) {
                pBlock->sleepingMass = SR_UTILS_NS::RawPointerHolder<std::array<int32_t, WaterBlock::VOLUME>>(
                    new std::array<int32_t, WaterBlock::VOLUME>(pSimulationBlock->mass)
                );

                /// Остаток течения затихшего блока рисовался бы пеной без конца
                pBlock->flow.fill(0);
                pBlock->version = ++m_nextVersion;
            }
            m_simulation.Deactivate(coord);
        }

        for (auto&& coord : m_simulation.GetWakeRequests()) {
            WaterBlock* pBlock = FindMutableBlock(coord);
            if (!pBlock) {
                continue;
            }
            pBlock->isSimulated = true;
            pBlock->isFlooded = true;
            ActivateSimulationBlock(*pBlock);
        }
    }

    bool WaterSystem::SimulationWorkerStep() {
        {
            std::unique_lock lock(m_simulationMutex);
            m_simulationCondition.wait(lock, [this]() {
                return m_isTickRequested || m_isStopSimulationWorker;
            });

            if (m_isStopSimulationWorker) {
                return false;
            }

            m_isTickRequested = false;
        }

        RunSimulationJob();

        std::lock_guard lock(m_simulationMutex);
        m_isTickDone = true;
        m_simulationCondition.notify_all();
        return true;
    }

    void WaterSystem::StopSimulationWorker() {
        {
            std::lock_guard lock(m_simulationMutex);
            m_isStopSimulationWorker = true;
            m_simulationCondition.notify_all();
        }

        if (m_pSimulationWorker) {
            m_pSimulationWorker->TryJoin();
            m_pSimulationWorker->Free();
            m_pSimulationWorker = nullptr;
        }

        std::lock_guard lock(m_simulationMutex);
        m_isTickRequested = false;
        m_isTickDone = false;
        m_isTickInFlight = false;
        m_isTickPending = false;
        m_isMeshJobPending = false;
        m_meshJobsCount = 0;
    }

    bool WaterSystem::AddWater(const SR_MATH_NS::FVector3& position, float_t volume) {
        Terrain* pTerrain = GetTerrain();
        if (!pTerrain || !m_simulate || volume <= 0.f) {
            return false;
        }

        const SR_MATH_NS::IVector3 point = GetNearestPoint(*pTerrain, pTerrain->ToTerrainSpace(position));
        const SR_MATH_NS::IVector3 coord = GetBlockOf(point);
        WaterBlock* pBlock = FindMutableBlock(coord);
        if (!pBlock) {
            return false;
        }

        FinishSimulationTick(*pTerrain);

        pBlock->isSimulated = true;
        pBlock->isFlooded = true;
        ActivateSimulationBlock(*pBlock);

        auto&& simulationBlock = m_simulation.Activate(coord);
        const SR_MATH_NS::IVector3 inBlock = point - coord * WaterBlock::SIZE;
        simulationBlock.mass[WaterBlockIndex(inBlock.x, inBlock.y, inBlock.z)] += static_cast<int32_t>(volume * static_cast<float_t>(WaterSimulation::UNIT));
        return true;
    }

    SR_UTILS_NS::String WaterSystem::GetSimulationInfo() const {
        WaitSimulationTick();

        SR_UTILS_NS::String info;
        SR_UTILS_NS::FormatTo(info, "active blocks: {}\n", m_simulation.GetBlocks().size());

        static const std::array<const char*, 6> directionNames = { "+x", "-x", "+y", "-y", "+z", "-z" };

        for (auto&& [coord, pBlock] : m_simulation.GetBlocks()) {
            int32_t changedCount = 0;
            int32_t worstIndex = 0;
            float_t worstFlux = 0.f;
            for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
                changedCount += pBlock->changed[index];
                for (int32_t direction = 0; direction < 6; ++direction) {
                    const float_t flux = pBlock->flux[static_cast<uint64_t>(index) * 6 + direction];
                    if (flux > worstFlux) {
                        worstFlux = flux;
                        worstIndex = index * 6 + direction;
                    }
                }
            }

            const int32_t cell = worstIndex / 6;
            const SR_MATH_NS::IVector3 local(cell % WaterBlock::SIZE, (cell / WaterBlock::SIZE) % WaterBlock::SIZE, cell / (WaterBlock::SIZE * WaterBlock::SIZE));

            SR_UTILS_NS::FormatTo(info, "block {} {} {}: maxFlow {} calm {} changed {} | flux {} {} at {} {} {} mass {} ground {} level {}\n",
                coord.x, coord.y, coord.z, pBlock->maxFlow, pBlock->calmTicks, changedCount,
                worstFlux, directionNames[worstIndex % 6], local.x, local.y, local.z,
                pBlock->mass[cell], pBlock->ground[cell], m_simulation.GetPotential(*pBlock, cell));

            for (int32_t direction = 0; direction < 6; ++direction) {
                static const std::array<SR_MATH_NS::IVector3, 6> offsets = {
                    SR_MATH_NS::IVector3(1, 0, 0), SR_MATH_NS::IVector3(-1, 0, 0), SR_MATH_NS::IVector3(0, 1, 0),
                    SR_MATH_NS::IVector3(0, -1, 0), SR_MATH_NS::IVector3(0, 0, 1), SR_MATH_NS::IVector3(0, 0, -1)
                };
                const SR_MATH_NS::IVector3 next = local + offsets[direction];
                if (next.x < 0 || next.y < 0 || next.z < 0 || next.x >= WaterBlock::SIZE || next.y >= WaterBlock::SIZE || next.z >= WaterBlock::SIZE) {
                    SR_UTILS_NS::FormatTo(info, "    {}: other block\n", directionNames[direction]);
                    continue;
                }
                const int32_t index = WaterBlockIndex(next.x, next.y, next.z);
                SR_UTILS_NS::FormatTo(info, "    {}: mass {} ground {} level {} height {} fluxBack {}\n", directionNames[direction],
                    pBlock->mass[index], pBlock->ground[index], m_simulation.GetPotential(*pBlock, index), pBlock->height[index],
                    pBlock->flux[static_cast<uint64_t>(index) * 6 + (direction ^ 1)]);
            }
        }

        return info;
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
        const int32_t index = WaterBlockIndex(inBlock.x, inBlock.y, inBlock.z);

        /// Вода заливки и симуляции стоит на уровне своего источника, а не водоёма этого места
        if ((pBlock->isTouched || pBlock->isSimulated) && (pBlock->fill[index] > 0 || pBlock->surfaceLevel > 0.f)) {
            const float_t level = pBlock->fill[index] > 0 ? pBlock->level[index] : pBlock->surfaceLevel;
            return level - WaterHeight(terrain, local);
        }

        const float_t depth = pBlock->depth[index];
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

    /// ------------------------------------------ водоёмы конечного объёма ------------------------------------------

    /// Точка в обмер водоёма; true - в её клетке есть пустота водоёма ниже исходного уровня
    static bool WaterSurveyPoint(const WaterLakes& lakes, WaterLake& lake, uint32_t id, bool isInside, float_t depth, float_t height, uint8_t ground, float_t voxelHeight, float_t area) {
        if (id != lake.id || !isInside || depth <= SR_WATER_NO_DEPTH * 0.5f) {
            return false;
        }

        if (!lake.hasLevel) {
            lake.level = height + depth;
            lake.hasLevel = true;
        }

        const float_t groundTop = WaterGroundTop(ground, height, voxelHeight);
        const float_t cellTop = height + voxelHeight * 0.5f;
        lakes.AddSurveyCell(lake, groundTop, cellTop, area);
        return groundTop < std::min(cellTop, lake.level);
    }

    SR_UTILS_NS::String WaterSystem::GetLakesInfo() const {
        SR_UTILS_NS::String info;
        for (auto&& [id, lake] : m_lakes.GetLakes()) {
            double_t volume = 0.0;
            for (auto&& layer : lake.layers) {
                volume += layer;
            }

            SR_UTILS_NS::FormatTo(info, "lake {}: level {} removed {} m3 drop {} applied {} | survey {} visited {} queued {} requested {} volume {} m3 layers {}\n",
                id, lake.level, lake.removed, lake.drop, lake.appliedDrop, lake.isSurveyed ? "done" : "running",
                lake.surveyVisited.size(), lake.surveyQueue.size(), lake.surveyRequested.size(), volume, lake.layers.size());
        }
        return info;
    }

    float_t WaterSystem::GetLakeDrop(uint32_t id) const {
        const WaterLake* pLake = m_lakes.Find(id);
        return pLake ? pLake->appliedDrop : 0.f;
    }

    void WaterSystem::UpdateLakes(Terrain& terrain, float_t dt) {
        if (m_lakes.GetLakes().empty()) {
            return;
        }

        SR_TRACY_ZONE;

        SurveyLakes(terrain);

        m_lakeApplyTime += dt;
        if (m_lakeApplyTime < WATER_LAKE_APPLY_INTERVAL) {
            return;
        }

        bool isApplied = false;
        for (auto&& [id, lake] : m_lakes.GetLakes()) {
            if (std::abs(lake.drop - lake.appliedDrop) >= WATER_LAKE_MIN_DROP_CHANGE) {
                ApplyLakeLevel(terrain, lake);
                isApplied = true;
            }
        }

        if (isApplied) {
            m_lakeApplyTime = 0.f;
            UpdateLakeShaderGlobals();
        }
    }

    void WaterSystem::SurveyLakes(Terrain& terrain) {
        for (auto&& [id, lake] : m_lakes.GetLakes()) {
            while (!lake.surveyQueue.empty()) {
                const SR_MATH_NS::IVector3 coord = lake.surveyQueue.back();

                if (const WaterBlock* pBlock = FindBlock(coord)) {
                    lake.surveyQueue.pop_back();
                    SurveyLoadedBlock(terrain, lake, *pBlock);
                    continue;
                }

                /// Вне оболочки террейна блок не запрашивается: воды водоёма там нет
                if (!terrain.IsVolumeIntersects(SR_MATH_NS::AABB(
                    GetPointPosition(terrain, coord * WaterBlock::SIZE),
                    GetPointPosition(terrain, coord * WaterBlock::SIZE + SR_MATH_NS::IVector3(WaterBlock::SIZE))
                ))) {
                    lake.surveyQueue.pop_back();
                    m_lakes.FinishSurveyBlock(lake, coord, false);
                    continue;
                }

                /// Блок, уже запрошенный для блоков воды, придёт и в обмер
                if (!m_queries.IsPending(coord) && (!m_queries.CanBegin() || !m_queries.Begin(terrain, coord))) {
                    break;
                }

                lake.surveyQueue.pop_back();
                lake.surveyRequested.insert(coord);
            }
        }
    }

    void WaterSystem::SurveyLoadedBlock(const Terrain& terrain, WaterLake& lake, const WaterBlock& block) {
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator ? pChunkGenerator->GetVoxelSize() : SR_MATH_NS::FVector3(1.f);
        const float_t voxelHeight = std::max(voxelSize.y, 0.001f);
        const float_t area = voxelSize.x * voxelSize.z;

        bool hasWater = false;
        if (block.lakeId == lake.id) {
            for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
                /// Обмер идёт по исходному уровню, а у блока глубина уже от опущенного
                const float_t depth = block.depth[index] + GetLakeDrop(block.lake[index]);
                hasWater = WaterSurveyPoint(m_lakes, lake, block.lake[index], block.inside[index] != 0, depth, block.height[index], block.ground[index], voxelHeight, area) || hasWater;
            }
        }

        m_lakes.FinishSurveyBlock(lake, block.coord, hasWater);
    }

    void WaterSystem::SurveyQueryResult(const Terrain& terrain, const TerrainDensityQueryResult& result) {
        auto&& pGenerator = dynamic_cast<TerrainChunkDataMarchingCubesGenerator*>(terrain.GetChunkDataGenerator());
        auto&& pChunkGenerator = terrain.GetChunkGenerator();

        for (auto&& [id, lake] : m_lakes.GetLakes()) {
            if (!lake.surveyRequested.contains(result.block)) {
                continue;
            }

            if (!pGenerator || !pChunkGenerator || !result.pValues) {
                m_lakes.FinishSurveyBlock(lake, result.block, false);
                continue;
            }

            SR_TRACY_ZONE;

            const float_t isoLevel = pGenerator->GetIsoLevel();
            const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator->GetVoxelSize();
            const float_t voxelHeight = std::max(voxelSize.y, 0.001f);
            const float_t area = voxelSize.x * voxelSize.z;
            const SR_MATH_NS::IVector3 origin = result.block * WaterBlock::SIZE;

            constexpr int32_t axis = SR_TERRAIN_DENSITY_QUERY_AXIS;

            bool hasWater = false;
            for (int32_t z = 0; z < WaterBlock::SIZE; ++z) {
                for (int32_t y = 0; y < WaterBlock::SIZE; ++y) {
                    for (int32_t x = 0; x < WaterBlock::SIZE; ++x) {
                        const int32_t queryIndex = (z * axis + y) * axis + x;
                        const uint32_t pointLake = static_cast<uint32_t>(std::max(result.pValues[queryIndex * WATER_VALUES_PER_POINT + 2], 0.f) + 0.5f);
                        if (pointLake != lake.id) {
                            continue;
                        }

                        const float_t depth = result.pValues[queryIndex * WATER_VALUES_PER_POINT];
                        const bool isInside = result.pValues[queryIndex * WATER_VALUES_PER_POINT + 1] > 0.5f;
                        const uint8_t ground = WaterQuantizeGround(result.pDensity[queryIndex], isoLevel, voxelHeight);
                        const float_t height = WaterHeight(terrain, GetPointPosition(terrain, origin + SR_MATH_NS::IVector3(x, y, z)));
                        hasWater = WaterSurveyPoint(m_lakes, lake, pointLake, isInside, depth, height, ground, voxelHeight, area) || hasWater;
                    }
                }
            }

            m_lakes.FinishSurveyBlock(lake, result.block, hasWater);
        }
    }

    void WaterSystem::ApplyLakeLevel(const Terrain& terrain, WaterLake& lake) {
        SR_TRACY_ZONE;

        const float_t delta = lake.drop - lake.appliedDrop;
        lake.appliedDrop = lake.drop;

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        const float_t voxelHeight = pChunkGenerator ? std::max(pChunkGenerator->GetVoxelSize().y, 0.001f) : 1.f;

        for (auto&& [coord, pBlock] : m_blocks) {
            WaterBlock& block = *pBlock;
            if (block.lakeId != lake.id) {
                continue;
            }

            for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
                if (block.lake[index] == lake.id && block.depth[index] > SR_WATER_NO_DEPTH * 0.5f) {
                    block.depth[index] -= delta;
                }
            }

            /// Воду блока с правками считает заливка, блока симуляции - симуляция: у них меняются только источники
            const bool keepsFlood = block.isTouched || block.isSimulated;
            if (!keepsFlood) {
                block.hasWater = false;
            }
            block.hasZoneWater = false;

            m_lostSources.clear();
            for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
                const bool wasSource = block.source[index] != 0;
                UpdatePointWater(block, index, voxelHeight, keepsFlood);
                if (wasSource && block.source[index] == 0) {
                    m_lostSources.emplace_back(index);
                }
            }

            block.version = ++m_nextVersion;

            if (block.isSimulated) {
                ActivateSimulationBlock(block);
                if (auto&& pSimulationBlock = m_simulation.FindBlock(coord)) {
                    /// Вода водоёма выше его нового уровня ушла вместе с объёмом, который его опустил
                    for (auto&& index : m_lostSources) {
                        pSimulationBlock->mass[index] = 0;
                    }
                    pSimulationBlock->isAllAwake = true;
                }
                m_simulation.WakeAround(coord);
            }
            else if (block.isTouched) {
                m_isFloodDirty = true;
            }
        }

        m_isSurfaceBlocksDirty = true;
    }

    void WaterSystem::UpdateLakeShaderGlobals() {
        auto&& globals = SR_GRAPH_NS::ShaderGlobals::Instance();

        uint32_t count = 0;
        for (auto&& [id, lake] : m_lakes.GetLakes()) {
            if (count >= WATER_MAX_SURFACE_LAKES) {
                break;
            }
            if (lake.appliedDrop <= 0.f) {
                continue;
            }
            globals.SetArrayElement(WATER_LAKES_NAME, count++, static_cast<float_t>(id), lake.appliedDrop, 0.f, 0.f);
        }

        globals.SetVector(WATER_LAKES_INFO_NAME, static_cast<float_t>(count), 0.f, 0.f, 0.f);
    }

    /// ------------------------------------------ меши блоков симуляции ------------------------------------------

    bool WaterSystem::IsMeshNeeded(const WaterBlock* pBlock, const SR_MATH_NS::IVector3& center) const {
        return pBlock && pBlock->isSimulated && pBlock->hasWater && WaterChebyshev(pBlock->coord - center) <= static_cast<int32_t>(m_floodRadius);
    }

    bool WaterSystem::CollectMeshJobs(Terrain& terrain, float_t dt) {
        m_meshJobTime = std::min(m_meshJobTime + dt, WATER_MESH_REBUILD_INTERVAL);

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (m_meshMaterial.empty() || !pPool) {
            DestroyMeshes();
            return false;
        }

        SR_TRACY_ZONE;

        const SR_MATH_NS::IVector3 center = GetBlockOf(GetNearestPoint(terrain, terrain.GetObserver().position));

        for (auto pIt = m_meshes.begin(); pIt != m_meshes.end(); ) {
            if (IsMeshNeeded(FindBlock(pIt->first), center)) {
                ++pIt;
                continue;
            }

            if (pIt->second.object && !pIt->second.object->IsDestroyed()) {
                pIt->second.object->Destroy();
            }
            pIt = m_meshes.erase(pIt);
        }

        if (m_meshJobTime < WATER_MESH_REBUILD_INTERVAL) {
            return false;
        }

        /// Меш блока зависит от клеток соседей у границы: с изменившимся блоком перестраиваются и они, иначе шов между
        /// мешами разных состояний воды разошёлся бы
        m_meshChanged.clear();
        for (auto&& [coord, pBlock] : m_blocks) {
            if (!IsMeshNeeded(pBlock.Get(), center)) {
                continue;
            }

            auto&& pIt = m_meshes.find(coord);
            if (pIt == m_meshes.end() || pIt->second.version != pBlock->version) {
                m_meshChanged.emplace_back(coord);
            }
        }

        m_meshRebuild.clear();
        for (auto&& coord : m_meshChanged) {
            for (int32_t z = -1; z <= 1; ++z) {
                for (int32_t y = -1; y <= 1; ++y) {
                    for (int32_t x = -1; x <= 1; ++x) {
                        const SR_MATH_NS::IVector3 neighbour = coord + SR_MATH_NS::IVector3(x, y, z);
                        if (IsMeshNeeded(FindBlock(neighbour), center)) {
                            m_meshRebuild.insert(neighbour);
                        }
                    }
                }
            }
        }

        for (auto&& [coord, entry] : m_meshes) {
            if (entry.isMoving) {
                m_meshRebuild.insert(coord);
            }
        }

        if (m_meshRebuild.empty()) {
            return false;
        }

        const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator->GetVoxelSize();
        const bool isSphere = terrain.GetShape() == TerrainShape::Sphere;
        const SR_MATH_NS::FVector3 sphereCenter = terrain.GetSphereCenter();

        m_meshJobsCount = 0;
        for (auto&& coord : m_meshRebuild) {
            const WaterBlock* pBlock = FindBlock(coord);

            if (m_meshJobsCount >= m_meshJobs.size()) {
                m_meshJobs.emplace_back();
            }
            auto&& job = m_meshJobs[m_meshJobsCount++];

            job.coord = coord;
            job.version = pBlock->version;
            job.settings.blockCoord = coord;
            job.settings.blockSize = WaterBlock::SIZE;
            job.settings.voxelSize = voxelSize;
            job.settings.isSphere = isSphere;
            job.settings.sphereCenter = sphereCenter;
            /// Вершины от начала блока: в координатах террейна на радиусе планеты float теряет миллиметры
            job.settings.origin = GetPointPosition(terrain, coord * WaterBlock::SIZE);
            job.settings.minFill = WATER_SURFACE_MIN_FILL;

            job.previous.clear();
            auto&& pIt = m_meshes.find(coord);
            if (pIt != m_meshes.end()) {
                job.previous.swap(pIt->second.corners);
            }
        }

        m_meshJobTime = 0.f;
        return true;
    }

    void WaterSystem::BuildMeshJobs() {
        SR_TRACY_ZONE;

        const WaterBlock* pCached = nullptr;
        SR_MATH_NS::IVector3 cachedCoord;
        bool hasCached = false;

        const WaterMeshBuilder::CellFunction cells = [this, &pCached, &cachedCoord, &hasCached](const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) {
            const SR_MATH_NS::IVector3 coord = GetBlockOf(point);
            if (!hasCached || coord != cachedCoord) {
                hasCached = true;
                cachedCoord = coord;
                pCached = FindBlock(coord);
            }

            const WaterBlock* pBlock = pCached;
            if (!pBlock) {
                return false;
            }

            const SR_MATH_NS::IVector3 inBlock = point - coord * WaterBlock::SIZE;
            const int32_t index = WaterBlockIndex(inBlock.x, inBlock.y, inBlock.z);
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

        for (uint32_t i = 0; i < m_meshJobsCount; ++i) {
            auto&& job = m_meshJobs[i];
            m_meshBuilder.Build(job.settings, cells, job.previous);

            auto&& vertices = m_meshBuilder.GetVertices();
            auto&& previousVertices = m_meshBuilder.GetPreviousVertices();
            auto&& normals = m_meshBuilder.GetNormals();
            auto&& flows = m_meshBuilder.GetFlows();
            auto&& previousFlows = m_meshBuilder.GetPreviousFlows();

            job.isMoving = false;
            job.indices.assign(m_meshBuilder.GetIndices().begin(), m_meshBuilder.GetIndices().end());
            job.corners.swap(m_meshBuilder.GetCorners());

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

    void WaterSystem::ApplyMeshJobs(Terrain& terrain) {
        SR_TRACY_ZONE;

        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (m_meshMaterial.empty() || !pPool) {
            m_meshJobsCount = 0;
            return;
        }

        for (uint32_t i = 0; i < m_meshJobsCount; ++i) {
            auto&& job = m_meshJobs[i];

            if (job.indices.empty()) {
                auto&& pIt = m_meshes.find(job.coord);
                if (pIt != m_meshes.end()) {
                    if (pIt->second.object && !pIt->second.object->IsDestroyed()) {
                        pIt->second.object->Destroy();
                    }
                    m_meshes.erase(pIt);
                }
                continue;
            }

            auto&& entry = m_meshes[job.coord];
            if (!entry.object || entry.object->IsDestroyed()) {
                pPool->SetChildrenTransient(true);
                entry.object = pPool->CreateChild("Water Mesh");
                if (!entry.object) {
                    m_meshes.erase(job.coord);
                    continue;
                }

                entry.mesh = entry.object->AddComponent<SR_GTYPES_NS::ProceduralMesh>();
                if (!entry.mesh) {
                    SR_ERROR("WaterSystem::ApplyMeshJobs() : failed to add water mesh!");
                    entry.object->Destroy();
                    m_meshes.erase(job.coord);
                    continue;
                }

                entry.object->SetLayer(m_surfaceLayer);
                entry.mesh->SetMaterial(m_meshMaterial);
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

        m_meshJobsCount = 0;
        m_meshBlendTime = 0.f;
        UpdateMeshBlend(0.f);
    }

    void WaterSystem::UpdateMeshBlend(float_t dt) {
        m_meshBlendTime = std::min(m_meshBlendTime + dt, WATER_MESH_REBUILD_INTERVAL);
        const float_t blend = m_meshBlendTime / WATER_MESH_REBUILD_INTERVAL;
        SR_GRAPH_NS::ShaderGlobals::Instance().SetVector(WATER_MESH_BLEND_NAME, blend, 0.f, 0.f, 0.f);
    }

    void WaterSystem::DestroyMeshes() {
        for (auto&& [coord, entry] : m_meshes) {
            if (entry.object && !entry.object->IsDestroyed()) {
                entry.object->Destroy();
            }
        }
        m_meshes.clear();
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

                    const float_t depth = block.surfaceLevel > 0.f ? block.surfaceLevel - block.height[index] : block.depth[index];
                    if (depth <= SR_WATER_NO_DEPTH * 0.5f) {
                        break;
                    }

                    /// Первая снизу точка не глубже вокселя - клетка у самой поверхности
                    if (depth >= 0.f && depth < voxelHeight) {
                        if (block.fill[index] >= WATER_SURFACE_MIN_FILL) {
                            state = 1;
                        }
                        else if (WaterCellFill(block.ground[index], depth, voxelHeight) > 0) {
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

        const bool hasMeshes = !m_meshMaterial.empty();

        auto&& blocks = m_surfaceCandidates;
        blocks.clear();
        for (auto&& [coord, pBlock] : m_blocks) {
            /// Сухой блок без пустоты под уровнем водоёма шейдер и без данных не заливает
            const bool isNeeded = pBlock->hasWater || pBlock->hasZoneWater;
            const bool hasOwnWater = (pBlock->isTouched && pBlock->isFlooded) || pBlock->isSimulated;
            /// Блок с мешем передаётся, только чтобы скрыть в нём воду водоёма: вне зоны водоёма её там нет
            const bool isMeshOnly = hasMeshes && pBlock->isSimulated && !pBlock->hasZoneWater;
            if (hasOwnWater && !isMeshOnly && pBlock->hasSurface && isNeeded && WaterChebyshev(coord - center) <= static_cast<int32_t>(m_floodRadius)) {
                blocks.emplace_back(pBlock.Get());
            }
        }

        /// Блоки с мешем - первыми: без них сетка колец рисовала бы воду водоёма поверх меша
        std::sort(blocks.begin(), blocks.end(), [&center, hasMeshes](const WaterBlock* pLeft, const WaterBlock* pRight) {
            if (hasMeshes && pLeft->isSimulated != pRight->isSimulated) {
                return pLeft->isSimulated;
            }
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

        const bool isOverflow = blocks.size() > SR_WATER_MAX_SURFACE_BLOCKS;
        if (isOverflow && !m_isSurfaceOverflow) {
            SR_WARN("WaterSystem::UpdateSurfaceBlocks() : {} blocks need the surface shader, it takes {}: water of the farthest is drawn at the level of its water body",
                blocks.size(), SR_WATER_MAX_SURFACE_BLOCKS);
        }
        m_isSurfaceOverflow = isOverflow;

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

            for (uint32_t i = 0; i < count; i += 4) {
                std::array<float_t, 4> levels = { };
                for (uint32_t part = 0; part < 4 && i + part < count; ++part) {
                    levels[part] = blocks[i + part]->surfaceLevel;
                }
                globals.SetArrayElement(WATER_SURFACE_LEVELS_NAME, i / 4, levels[0], levels[1], levels[2], levels[3]);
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

        /// Камера над самой поверхностью: ближняя плоскость уже под водой, линию раздела рисует шейдер толщи
        bool isNearSurface = isUnderwater;
        if (!isUnderwater && depth > -WATER_CAMERA_SURFACE_MARGIN) {
            const SR_MATH_NS::FVector3 up = terrain.GetShape() == TerrainShape::Sphere
                ? (observer - terrain.GetSphereCenter()).Normalized()
                : SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
            const SR_MATH_NS::FVector3 below = observer - up * WATER_CAMERA_SURFACE_MARGIN;
            isNearSurface = GetLocalDepth(terrain, below) > 0.f && GetLocalFill(terrain, below) > 0.f;
        }

        SR_GRAPH_NS::ShaderGlobals::Instance().SetVector(WATER_CAMERA_NAME, isNearSurface ? 1.f : 0.f, isNearSurface ? depth : 0.f, 0.f, 0.f);
        const bool isVolumeNeeded = isNearSurface;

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

            m_volumeObject->SetEnabled(isVolumeNeeded);
            m_isVolumeEnabled = isVolumeNeeded;
        }
        else if (isVolumeNeeded != m_isVolumeEnabled) {
            m_volumeObject->SetEnabled(isVolumeNeeded);
            m_isVolumeEnabled = isVolumeNeeded;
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

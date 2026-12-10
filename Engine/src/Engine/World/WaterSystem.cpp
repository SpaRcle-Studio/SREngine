//
// Created by Monika on 08.12.2026.
//

#include <Engine/World/WaterSystem.h>
#include <Engine/World/WaterGrid.h>

#include <Graphics/Render/ShaderGlobals.h>

#include <Physics/GravityField.h>

#include <Codegen/WaterSystem.generated.hpp>

namespace SR_CORE_NS {
    static const SR_UTILS_NS::String WATER_CAMERA_NAME = "waterCamera";

    /// Значений компьюта уровня воды на точку: глубина, признак водоёма и номер водоёма конечного объёма
    static constexpr uint32_t WATER_VALUES_PER_POINT = 3;
    /// Уровни водоёмов применяются к блокам не чаще (с) и при изменении не меньше (м): применение пересчитывает их воду
    static constexpr float_t WATER_LAKE_APPLY_INTERVAL = 0.25f;
    static constexpr float_t WATER_LAKE_MIN_DROP_CHANGE = 0.01f;
    /// Выше поверхности ближе этого (м) камера включает толщу воды: ближняя плоскость может быть под водой
    static constexpr float_t WATER_CAMERA_SURFACE_MARGIN = 0.5f;
    /// Версия формата WriteState: новее не загружается
    static constexpr uint32_t WATER_STATE_VERSION = 2;
    /// Частиц брызг от упавшей массы воды не больше
    static constexpr float_t WATER_SPLASH_BURST_MAX = 400.f;
    /// Оторвавшаяся часть воды меньше (м³) падает в сетке, а не каплей
    static constexpr float_t WATER_PROJECTILE_MIN_VOLUME = 0.02f;
    /// Ускорение капли вне полей тяготения (м/с^2)
    static constexpr float_t WATER_PROJECTILE_GRAVITY = 9.81f;
    /// Клетка с таким грунтом или водой (из 255) - опора, о которую разбивается капля
    static constexpr uint8_t WATER_PROJECTILE_HIT = 128;

    static_assert(WaterSimulationBlock::SIZE == WaterBlock::SIZE);

    Terrain* WaterSystem::GetTerrain() const {
        auto&& pGameObject = GetGameObject();
        if (!pGameObject) {
            return nullptr;
        }
        return pGameObject->GetComponent<Terrain>().Get();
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

        const SR_MATH_NS::IVector3 center = WaterGrid::GetBlockOf(WaterGrid::GetNearestPoint(*pTerrain, pTerrain->GetObserver().position));

        /// Капли только читают блоки воды: летят и во время тика, а упавшие ждут его конца
        FlyProjectiles(*pTerrain, dt);

        if (m_isTickInFlight) {
            if (!m_worker.IsDone()) {
                /// Тик ещё читает блоки воды: в этом кадре они только рисуются
                m_simulationTime = std::min(m_simulationTime + dt, GetSimulationStep());
                m_meshes.AddTime(dt);
                UpdateView(*pTerrain, center, dt);
                return;
            }

            FinishSimulationTick(*pTerrain);
        }

        m_queries.SetValuesShader(m_waterShader);
        m_queries.SetValuesPerPoint(WATER_VALUES_PER_POINT);
        m_queries.SetMaxInFlight(m_maxQueriesInFlight);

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
        LandProjectiles(*pTerrain);

        const bool isTick = UpdateSimulation(*pTerrain, dt);
        const bool isMeshes = m_meshes.Collect(*pTerrain, m_blocks, m_meshMaterial, m_floodRadius, dt);
        if (isTick || isMeshes) {
            StartSimulationTick(isTick, isMeshes);
        }

        UpdateView(*pTerrain, center, dt);
    }

    void WaterSystem::UpdateView(Terrain& terrain, const SR_MATH_NS::IVector3& center, float_t dt) {
        m_meshes.UpdateBlend(dt);
        /// Падающая вода проходит клетку за тик: струя во всю клетку роняет её объём каждый тик
        const SR_MATH_NS::FVector3 voxelSize = WaterGrid::GetVoxelSize(terrain);
        const float_t fullStreamRate = m_splashRate * voxelSize.x * voxelSize.y * voxelSize.z * std::max(m_simulationRate, 1.f);
        m_splashes.Update(terrain, m_splashPrefab, fullStreamRate, m_meshes, dt);

        m_drops.Update(terrain, m_dropMaterial.empty() ? m_meshMaterial : m_dropMaterial, m_surfaceLayer, m_projectiles.GetProjectiles(), voxelSize.x * voxelSize.y * voxelSize.z, dt);
        m_surface.Update(terrain, m_surfaceMaterial, m_surfaceLayer, m_surfaceRings, m_surfaceSegments, m_surfaceInnerRadius, m_surfaceDistance);
        m_surface.UpdateBlocks(terrain, m_blocks, center, m_floodRadius, !m_meshMaterial.empty());
        UpdateUnderwater(terrain);
    }

    SR_UTILS_NS::Vector<WaterSystem*>& WaterSystem::GetActiveSystems() {
        static SR_UTILS_NS::Vector<WaterSystem*> systems;
        return systems;
    }

    void WaterSystem::Register() {
        if (m_isRegistered) {
            return;
        }
        GetActiveSystems().emplace_back(this);
        m_isRegistered = true;
    }

    void WaterSystem::Unregister() {
        if (!m_isRegistered) {
            return;
        }
        GetActiveSystems().erase_if([this](WaterSystem* pSystem) {
            return pSystem == this;
        });
        m_isRegistered = false;
    }

    WaterSystem* WaterSystem::FindAt(const SR_MATH_NS::FVector3& position) {
        for (auto&& pSystem : GetActiveSystems()) {
            if (pSystem->GetDepthAt(position) > SR_WATER_NO_DEPTH * 0.5f) {
                return pSystem;
            }
        }
        return nullptr;
    }

    void WaterSystem::OnEnable() {
        Super::OnEnable();
        Register();
    }

    void WaterSystem::OnDisable() {
        Unregister();
        StopSimulationWorker();
        m_queries.Shutdown();
        m_simulation.Clear();
        m_projectiles.Clear();
        m_landedProjectiles.clear();
        m_store.Clear();
        m_lakes.Clear();
        m_surface.UpdateLakes(m_lakes);
        m_meshes.Destroy();
        m_drops.Destroy();
        m_splashes.Destroy();
        m_blocks.clear();
        m_dirtyBlocks.clear();
        m_editBlocks.clear();
        m_surface.Destroy();
        m_underwater.Destroy();
        Super::OnDisable();
    }

    void WaterSystem::OnDestroy() {
        Unregister();
        StopSimulationWorker();
        m_queries.Shutdown();
        m_simulation.Clear();
        m_projectiles.Clear();
        m_landedProjectiles.clear();
        m_meshes.Destroy();
        m_drops.Destroy();
        m_splashes.Destroy();
        m_surface.Destroy();
        m_underwater.Destroy();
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
            const SR_MATH_NS::IVector3 minBlock = WaterGrid::GetBlockOf(WaterGrid::GetNearestPoint(terrain, bounds.min) - SR_MATH_NS::IVector3(1));
            const SR_MATH_NS::IVector3 maxBlock = WaterGrid::GetBlockOf(WaterGrid::GetNearestPoint(terrain, bounds.max) + SR_MATH_NS::IVector3(1));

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
            if (WaterGrid::Chebyshev(coord - center) <= radius) {
                m_editBlocks.insert(coord);
            }
        });
    }

    bool WaterSystem::IsNearEditBlock(const SR_MATH_NS::IVector3& coord) const {
        if (m_editBlocks.contains(coord)) {
            return true;
        }
        for (auto&& direction : WaterGrid::DIRECTIONS) {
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

        if (!WaterGrid::IsBlockInTerrain(terrain, coord)) {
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
            for (auto&& direction : WaterGrid::DIRECTIONS) {
                if (!RequestBlock(terrain, coord + direction)) {
                    return;
                }
            }
        }

        /// Незагруженный сосед для симуляции - стена: вода в него не течёт и его не будит
        for (auto&& [coord, pBlock] : m_simulation.GetBlocks()) {
            for (auto&& direction : WaterGrid::DIRECTIONS) {
                if (!RequestBlock(terrain, coord + direction)) {
                    return;
                }
            }
        }

        /// Капля ждёт незагруженные блоки на своём пути
        for (auto&& coord : m_projectileBlocks) {
            for (int32_t z = -1; z <= 1; ++z) {
                for (int32_t y = -1; y <= 1; ++y) {
                    for (int32_t x = -1; x <= 1; ++x) {
                        if (!RequestBlock(terrain, coord + SR_MATH_NS::IVector3(x, y, z))) {
                            return;
                        }
                    }
                }
            }
        }
    }

    bool WaterSystem::IsNearSimulatedBlock(const SR_MATH_NS::IVector3& coord) const {
        for (auto&& direction : WaterGrid::DIRECTIONS) {
            const WaterBlock* pNeighbour = FindBlock(coord + direction);
            if (m_simulation.FindBlock(coord + direction) || (pNeighbour && pNeighbour->isSimulated) || m_store.Contains(coord + direction)) {
                return true;
            }
        }
        return false;
    }

    bool WaterSystem::IsNearActiveSimulation(const SR_MATH_NS::IVector3& coord) const {
        for (auto&& direction : WaterGrid::DIRECTIONS) {
            if (m_simulation.FindBlock(coord + direction)) {
                return true;
            }
        }
        return false;
    }

    bool WaterSystem::IsBlockWanted(const SR_MATH_NS::IVector3& coord, const SR_MATH_NS::IVector3& center) const {
        /// С запасом в блок: наблюдатель на границе блоков не перезапрашивает их на каждом шаге
        const int32_t keepRadius = static_cast<int32_t>(m_blocksRadius) + 1;

        /// Активная симуляция держит массу у себя, а в незагруженный сосед вода не течёт; сосед с правками после
        /// перезагрузки на время пуст и стал бы для неё стоком
        if (WaterGrid::Chebyshev(coord - center) <= keepRadius || IsNearEditBlock(coord) || m_simulation.FindBlock(coord) || IsNearActiveSimulation(coord)) {
            return true;
        }

        /// Капля вернёт массу в блоки вокруг себя
        for (auto&& projectileBlock : m_projectileBlocks) {
            if (WaterGrid::Chebyshev(coord - projectileBlock) <= 1) {
                return true;
            }
        }
        return false;
    }

    bool WaterSystem::IsStoredWater(const WaterBlock& block) const {
        /// Сосед симуляции с правками, загруженный заново, сразу симулируется, а без сохранённой массы - пустым
        return block.isSimulated || (block.isTouched && block.isFlooded && IsNearSimulatedBlock(block.coord));
    }

    void WaterSystem::ReleaseFarBlocks(const SR_MATH_NS::IVector3& center) {
        m_releasedBlocks.clear();
        for (auto&& [coord, pBlock] : m_blocks) {
            if (!IsBlockWanted(coord, center)) {
                m_releasedBlocks.emplace_back(coord);
            }
        }

        if (m_releasedBlocks.empty()) {
            return;
        }

        /// Соседство с симуляцией - пока выгружаемые соседи на месте
        if (m_simulate) {
            for (auto&& coord : m_releasedBlocks) {
                const WaterBlock* pBlock = FindBlock(coord);
                if (pBlock && IsStoredWater(*pBlock)) {
                    StoreBlock(*pBlock);
                }
            }
        }

        for (auto&& coord : m_releasedBlocks) {
            auto&& pIt = m_blocks.find(coord);
            if (pIt == m_blocks.end()) {
                continue;
            }

            m_dirtyBlocks.erase(std::remove_if(m_dirtyBlocks.begin(), m_dirtyBlocks.end(), [&coord](const DirtyBlock& dirty) {
                return dirty.coord == coord;
            }), m_dirtyBlocks.end());

            /// Остальные выгружаемые блоки - не соседи блоков с правками в радиусе заливки: на неё не влияют
            if (pIt->second->isTouched) {
                m_surface.MarkBlocksDirty();
                m_isFloodDirty = true;
            }

            m_blocks.erase(pIt);
        }
    }

    void WaterSystem::StoreBlock(const WaterBlock& block) {
        GetBlockMass(block, m_storeMass);
        GetBlockLakes(block, m_storeLakes);
        m_store.Store(block.coord, m_storeMass, m_storeLakes);
    }

    void WaterSystem::GetBlockMass(const WaterBlock& block, WaterStore::Mass& mass) const {
        if (const WaterSimulationBlock* pSimulationBlock = m_simulation.FindBlock(block.coord)) {
            mass = pSimulationBlock->mass;
            return;
        }

        if (auto&& pMass = block.sleepingMass.Get()) {
            mass = *pMass;
            return;
        }

        for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
            mass[index] = static_cast<int32_t>(GetPointMass(block, index) * static_cast<float_t>(WaterSimulation::UNIT));
        }
    }

    void WaterSystem::GetBlockLakes(const WaterBlock& block, SR_UTILS_NS::Vector<WaterStoredLake>& lakes) const {
        lakes.clear();
        if (!block.hasLakes) {
            return;
        }

        for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
            const uint32_t id = block.lake[index];
            if (id == 0) {
                continue;
            }

            auto&& pIt = std::find_if(lakes.begin(), lakes.end(), [id](const WaterStoredLake& lake) {
                return lake.id == id;
            });
            if (pIt == lakes.end()) {
                lakes.emplace_back(WaterStoredLake { id, GetLakeDrop(id) });
            }
        }
    }

    void WaterSystem::RestoreStoredBlock(const Terrain& terrain, WaterBlock& block, WaterStore::Mass& mass, const SR_UTILS_NS::Vector<WaterStoredLake>& lakes) {
        SR_TRACY_ZONE;

        const float_t voxelHeight = WaterGrid::GetVoxelHeight(terrain);
        m_simulation.SetVoxelHeight(WaterGrid::GetVoxelSize(terrain).y);
        m_jobVoxelHeight = voxelHeight;

        /// Водоём опустился, пока блок был выгружен: вода клеток, переставших быть его водой, ушла с опусканием, как
        /// в ApplyLakeLevel, а остальное стекает в симуляции
        bool isLakeChanged = false;
        for (auto&& storedLake : lakes) {
            const float_t change = GetLakeDrop(storedLake.id) - storedLake.drop;
            if (SR_EQUALS(change, 0.f)) {
                continue;
            }

            isLakeChanged = true;
            for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
                if (block.lake[index] != storedLake.id || block.inside[index] == 0 || block.source[index] != 0 || block.depth[index] <= SR_WATER_NO_DEPTH * 0.5f) {
                    continue;
                }

                const float_t storedDepth = block.depth[index] + change;
                if (WaterGrid::CellFill(block.ground[index], storedDepth, voxelHeight) > 0 && WaterGrid::CellFill(block.originalGround[index], storedDepth, voxelHeight) > 0) {
                    mass[index] = 0;
                }
            }
        }

        block.isSimulated = true;
        block.isFlooded = true;
        block.sleepingMass = SR_UTILS_NS::RawPointerHolder<std::array<int32_t, WaterBlock::VOLUME>>(new std::array<int32_t, WaterBlock::VOLUME>(mass));

        const WaterSimulationBlock* pSimulationBlock = nullptr;
        if (isLakeChanged) {
            ActivateSimulationBlock(block);
            pSimulationBlock = m_simulation.FindBlock(block.coord);
        }
        else {
            if (!m_pRestoreBlock) {
                m_pRestoreBlock = SR_UTILS_NS::RawPointerHolder<WaterSimulationBlock>(new WaterSimulationBlock());
            }
            FillSimulationBlock(block, *m_pRestoreBlock, true);
            pSimulationBlock = m_pRestoreBlock.Get();
        }

        m_restoreView.coord = block.coord;
        m_restoreView.isValid = true;
        StageBlockWater(m_restoreView, *pSimulationBlock, block);
        ApplySimulationBlock(terrain, block, m_restoreView);
    }

    void WaterSystem::ApplyQueryResult(Terrain& terrain, const TerrainDensityQueryResult& result) {
        SR_TRACY_ZONE;

        auto&& pGenerator = dynamic_cast<TerrainChunkDataMarchingCubesGenerator*>(terrain.GetChunkDataGenerator());
        if (!pGenerator || !terrain.GetChunkGenerator()) {
            return;
        }

        const float_t isoLevel = pGenerator->GetIsoLevel();
        const float_t voxelHeight = WaterGrid::GetVoxelHeight(terrain);

        constexpr int32_t axis = SR_TERRAIN_DENSITY_QUERY_AXIS;

        auto&& pBlock = m_blocks[result.block];

        /// Загруженный блок запрашивается снова после изменения плотности рядом с ним или всего террейна
        const bool isDensityChange = static_cast<bool>(pBlock);
        bool isGroundChanged = false;
        bool isRestored = false;
        if (pBlock) {
            for (int32_t index = 0; index < WaterBlock::VOLUME && !isGroundChanged; ++index) {
                const int32_t x = index % WaterBlock::SIZE;
                const int32_t y = (index / WaterBlock::SIZE) % WaterBlock::SIZE;
                const int32_t z = index / (WaterBlock::SIZE * WaterBlock::SIZE);
                const float_t density = result.pDensity[(z * axis + y) * axis + x];
                isGroundChanged = WaterGrid::QuantizeGround(density, isoLevel, voxelHeight) != pBlock->ground[index];
            }
        }
        else {
            pBlock = SR_UTILS_NS::RawPointerHolder<WaterBlock>(new WaterBlock());
            isRestored = m_simulate && m_store.Take(result.block, m_storeMass, m_storeLakes);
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
        const bool isSimulated = !isRestored && m_simulate && (pBlock->isSimulated || isGroundChanged || isTouchedNearSimulation);

        /// Блок с правками до новой заливки держит прежнюю: иначе вода мигает на каждую правку
        const bool keepsFlood = (pBlock->isTouched && wasTouched) || isSimulated;
        if (!keepsFlood) {
            pBlock->isFlooded = false;
            pBlock->hasSurface = false;
            pBlock->hasWater = false;
            pBlock->surfaceLevel = 0.f;
        }

        pBlock->hasZoneWater = false;
        pBlock->hasLakes = false;

        for (int32_t z = 0; z < WaterBlock::SIZE; ++z) {
            for (int32_t y = 0; y < WaterBlock::SIZE; ++y) {
                for (int32_t x = 0; x < WaterBlock::SIZE; ++x) {
                    const int32_t queryIndex = (z * axis + y) * axis + x;
                    const int32_t index = WaterGrid::BlockIndex(x, y, z);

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
                        pBlock->hasLakes = true;
                    }

                    const float_t density = result.pDensity[queryIndex];
                    const uint8_t ground = WaterGrid::QuantizeGround(density, isoLevel, voxelHeight);
                    uint8_t originalGround = ground;
                    if (result.pDensityOffsets) {
                        originalGround = WaterGrid::QuantizeGround(density - result.pDensityOffsets[queryIndex], isoLevel, voxelHeight);
                    }

                    pBlock->depth[index] = depth;
                    pBlock->ground[index] = ground;
                    pBlock->originalGround[index] = originalGround;
                    pBlock->height[index] = WaterGrid::Height(terrain, WaterGrid::GetPointPosition(terrain, origin + SR_MATH_NS::IVector3(x, y, z)));
                    pBlock->lake[index] = lake;
                    pBlock->inside[index] = isInside ? 1 : 0;
                    UpdatePointWater(*pBlock, index, voxelHeight, keepsFlood);
                }
            }
        }

        if (isRestored) {
            RestoreStoredBlock(terrain, *pBlock, m_storeMass, m_storeLakes);

            /// Вода блока симуляции - семена заливки соседей с правками
            if (pBlock->isTouched || IsNearEditBlock(result.block)) {
                m_isFloodDirty = true;
            }
        }
        else if (isSimulated) {
            pBlock->isSimulated = true;
            pBlock->isFlooded = true;
            ActivateSimulationBlock(*pBlock);
            m_surface.MarkBlocksDirty();
        }
        /// Вода блока с правками - результат заливки, она зависит и от соседей
        else if (pBlock->isTouched || wasTouched || IsNearEditBlock(result.block)) {
            m_isFloodDirty = true;
        }

        if (pBlock->isTouched || wasTouched) {
            m_surface.MarkBlocksDirty();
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
        const uint8_t potential = WaterGrid::CellFill(block.ground[index], depth, voxelHeight);

        /// Источник - вода, которая стоит здесь и без правок: по плотности до правок
        const bool isSource = isInside && potential > 0 && WaterGrid::CellFill(block.originalGround[index], depth, voxelHeight) > 0;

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
        return !WaterGrid::IsBlockInTerrain(terrain, coord);
    }

    bool WaterSystem::IsFloodReady(const Terrain& terrain) const {
        for (auto&& coord : m_editBlocks) {
            if (!IsBlockAvailable(terrain, coord)) {
                return false;
            }
            for (auto&& direction : WaterGrid::DIRECTIONS) {
                if (!IsBlockAvailable(terrain, coord + direction)) {
                    return false;
                }
            }
        }
        return true;
    }

    void WaterSystem::Flood(const Terrain& terrain) {
        SR_TRACY_ZONE;

        m_flood.Flood(m_blocks, WaterGrid::GetVoxelHeight(terrain));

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
            WaterSurface::BuildColumns(terrain, *pBlock);

            /// Вода заливки - резервуар для соседней симуляции, до заливки блок для неё - стена
            m_simulation.WakeAround(coord);
        }

        m_surface.MarkBlocksDirty();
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
        FillSimulationBlock(block, m_simulation.Activate(block.coord), isNew);

        /// Пока блок в симуляции, его масса - там
        block.sleepingMass.Reset();
    }

    void WaterSystem::FillSimulationBlock(const WaterBlock& block, WaterSimulationBlock& simulationBlock, bool isNew) const {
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
    }

    bool WaterSystem::GetSimulationBoundary(const SR_MATH_NS::IVector3& point, WaterSimulationBoundaryCell& cell) const {
        const SR_MATH_NS::IVector3 coord = WaterGrid::GetBlockOf(point);
        const WaterBlock* pBlock = FindBlock(coord);
        if (!pBlock) {
            return false;
        }

        const SR_MATH_NS::IVector3 inBlock = point - coord * WaterBlock::SIZE;
        const int32_t index = WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z);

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

    void WaterSystem::StageSimulationBlocks() {
        SR_TRACY_ZONE;

        m_simulationViewsCount = 0;
        for (auto&& [coord, pSimulationBlock] : m_simulation.GetBlocks()) {
            if (!pSimulationBlock->isChanged) {
                continue;
            }

            if (m_simulationViewsCount >= m_simulationViews.size()) {
                m_simulationViews.emplace_back();
            }
            m_simulationViews[m_simulationViewsCount++].coord = coord;
        }

        const SR_HTYPES_NS::Function<void(uint32_t)> stage = [this](uint32_t i) {
            StageSimulationBlock(m_simulationViews[i]);
        };
        RunParallel(m_simulationViewsCount, stage);
    }

    void WaterSystem::StageSimulationBlock(SimulationView& view) const {
        const WaterSimulationBlock* pSimulationBlock = m_simulation.FindBlock(view.coord);
        const WaterBlock* pBlock = FindBlock(view.coord);
        view.isValid = pSimulationBlock && pBlock;
        if (view.isValid) {
            StageBlockWater(view, *pSimulationBlock, *pBlock);
        }
    }

    void WaterSystem::StageBlockWater(SimulationView& view, const WaterSimulationBlock& simulationBlock, const WaterBlock& block) const {
        const float_t voxelHeight = m_jobVoxelHeight;

        view.hasWater = false;
        view.flow.fill(0);
        view.surfaceLevelSamples.clear();

        float_t highest = 0.f;

        /// Растекание за тик в долях объёма клетки - в скорость слоя воды клетки
        const float_t flowScale = voxelHeight * std::max(m_jobSimulationRate, 1.f) * 127.f / SR_WATER_MAX_FLOW;

        for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
            const uint8_t fill = static_cast<uint8_t>(WaterSimulation::GetFill(simulationBlock, index) * 255.f + 0.5f);
            view.fill[index] = fill;
            if (fill == 0) {
                view.level[index] = block.level[index];
                continue;
            }

            view.level[index] = m_simulation.GetPotential(simulationBlock, index);
            view.hasWater = true;

            /// Тонкий слой разгонялся бы делением на свою толщину до бесконечности
            const float_t* pFlux = &simulationBlock.flux[static_cast<uint64_t>(index) * 6];
            const float_t scale = flowScale / std::max(static_cast<float_t>(fill) / 255.f, 0.25f);
            for (int32_t axis = 0; axis < 3; ++axis) {
                const float_t value = (pFlux[axis * 2] - pFlux[axis * 2 + 1]) * scale;
                view.flow[static_cast<uint64_t>(index) * 3 + axis] = static_cast<int8_t>(std::clamp(value, -127.f, 127.f));
            }

            /// Давление поднимает потенциал выше клетки, а видимая поверхность - не выше её верха
            const float_t surface = std::min(view.level[index], block.height[index] + voxelHeight * 0.5f);
            highest = std::max(highest, surface);

            /// Поверхность воды проходит через неполные клетки
            if (fill >= SR_WATER_SURFACE_MIN_FILL && fill < 255) {
                view.surfaceLevelSamples.emplace_back(surface);
            }
        }

        /// Шейдер поверхности знает один уровень на блок: берётся уровень большинства клеток с поверхностью, иначе
        /// падающая вода и всплески давления поднимали бы его над водой блока и она пропадала
        view.surfaceLevel = highest;
        auto&& samples = view.surfaceLevelSamples;
        if (!samples.empty()) {
            std::sort(samples.begin(), samples.end());

            const float_t window = voxelHeight * 0.25f;
            uint64_t bestStart = 0;
            uint64_t bestCount = 0;
            uint64_t end = 0;

            for (uint64_t start = 0; start < samples.size(); ++start) {
                while (end < samples.size() && samples[end] - samples[start] <= window) {
                    ++end;
                }
                if (end - start > bestCount) {
                    bestCount = end - start;
                    bestStart = start;
                }
            }

            view.surfaceLevel = samples[bestStart + bestCount / 2];
        }
    }

    void WaterSystem::ApplySimulationBlock(const Terrain& terrain, WaterBlock& block, const SimulationView& view) {
        block.fill = view.fill;
        block.level = view.level;
        block.flow = view.flow;
        block.hasWater = view.hasWater;
        block.surfaceLevel = view.surfaceLevel;
        block.version = ++m_nextVersion;

        /// Воду блока рисует его меш: сетка колец в нём отбрасывается целиком
        if (!m_meshMaterial.empty()) {
            block.surfaceWords.fill(0.f);
            block.hasSurface = true;
        }
        else {
            WaterSurface::BuildColumns(terrain, block);
        }

        m_surface.MarkBlocksDirty();
    }

    bool WaterSystem::UpdateSimulation(Terrain& terrain, float_t dt) {
        if (!m_simulate) {
            if (!m_simulation.GetBlocks().empty()) {
                m_simulation.Clear();
            }
            m_store.Clear();
            m_projectiles.Clear();
            m_landedProjectiles.clear();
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

        m_simulation.SetVoxelHeight(WaterGrid::GetVoxelSize(terrain).y);
        m_jobVoxelHeight = WaterGrid::GetVoxelHeight(terrain);

        const SR_MATH_NS::FVector3 voxelSize = WaterGrid::GetVoxelSize(terrain);
        const float_t cellVolume = std::max(voxelSize.x * voxelSize.y * voxelSize.z, 1e-6f);
        m_jobProjectileSettings.voxelSize = voxelSize;
        m_jobProjectileSettings.minPointMass = WaterSimulation::UNIT * static_cast<int32_t>(SR_WATER_SURFACE_MIN_FILL) / 255;
        m_jobProjectileSettings.minDetachMass = static_cast<int64_t>(WATER_PROJECTILE_MIN_VOLUME / cellVolume * static_cast<float_t>(WaterSimulation::UNIT));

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

    void WaterSystem::EnsureSimulationFunctions() {
        if (m_simulationBoundary) {
            return;
        }

        m_simulationBoundary = [this](const SR_MATH_NS::IVector3& point, WaterSimulationBoundaryCell& cell) {
            return GetSimulationBoundary(point, cell);
        };
        m_simulationParallel = [this](uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job) {
            m_worker.ParallelFor(count, job);
        };
        m_worker.SetJob([this]() {
            RunSimulationJob();
        });
    }

    void WaterSystem::RunParallel(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job) {
        EnsureSimulationFunctions();
        m_simulationParallel(count, job);
    }

    void WaterSystem::StartSimulationTick(bool isTick, bool isMeshes) {
        EnsureSimulationFunctions();

        m_isTickInFlight = true;
        m_isTickPending = isTick;
        m_isMeshJobPending = isMeshes;
        m_jobSimulationRate = m_simulationRate;

        m_worker.Request();
    }

    void WaterSystem::RunSimulationJob() {
        if (m_isMeshJobPending) {
            m_meshes.Build(m_blocks, m_simulationParallel);
        }

        if (m_isTickPending) {
            {
                SR_TRACY_ZONE_N("Water simulation tick");
                m_simulation.Tick(m_simulationBoundary, m_simulationParallel);
            }
            /// Оторвавшаяся вода уходит из сетки до того, как вода блоков считается для потока сцены
            m_projectiles.Detach(m_simulation, m_simulationBoundary, m_jobProjectileSettings);
            StageSimulationBlocks();
        }
    }

    void WaterSystem::WaitSimulationTick() const {
        if (m_isTickInFlight) {
            m_worker.Wait();
        }
    }

    void WaterSystem::FinishSimulationTick(Terrain& terrain) {
        if (!m_isTickInFlight) {
            return;
        }

        WaitSimulationTick();
        m_isTickInFlight = false;

        if (m_isMeshJobPending) {
            m_isMeshJobPending = false;
            m_meshes.Apply(terrain, m_meshMaterial, m_surfaceLayer);
        }

        if (m_isTickPending) {
            m_isTickPending = false;
            ApplySimulationTick(terrain);
        }
    }

    void WaterSystem::ApplySimulationTick(const Terrain& terrain) {
        SR_TRACY_ZONE;

        m_projectiles.AdoptDetached();

        if (!m_simulation.GetReservoirExchange().empty()) {
            const SR_MATH_NS::FVector3 voxelSize = WaterGrid::GetVoxelSize(terrain);
            const double_t cellVolume = static_cast<double_t>(voxelSize.x) * voxelSize.y * voxelSize.z;

            for (auto&& [id, exchange] : m_simulation.GetReservoirExchange()) {
                auto&& lake = m_lakes.Touch(id, WaterGrid::GetBlockOf(exchange.point));
                m_lakes.AddExchange(lake, static_cast<double_t>(exchange.mass) / static_cast<double_t>(WaterSimulation::UNIT) * cellVolume);
            }
        }

        for (uint32_t i = 0; i < m_simulationViewsCount; ++i) {
            auto&& view = m_simulationViews[i];
            if (!view.isValid) {
                continue;
            }
            if (WaterBlock* pBlock = FindMutableBlock(view.coord)) {
                ApplySimulationBlock(terrain, *pBlock, view);
            }
        }
        m_simulationViewsCount = 0;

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

    void WaterSystem::StopSimulationWorker() {
        m_worker.Stop();
        m_isTickInFlight = false;
        m_isTickPending = false;
        m_isMeshJobPending = false;
        m_meshes.CancelJobs();
        m_simulationViewsCount = 0;
    }

    bool WaterSystem::AddWater(const SR_MATH_NS::FVector3& position, float_t volume) {
        Terrain* pTerrain = GetTerrain();
        if (!pTerrain || !m_simulate || volume <= 0.f) {
            return false;
        }

        const SR_MATH_NS::IVector3 point = WaterGrid::GetNearestPoint(*pTerrain, pTerrain->ToTerrainSpace(position));
        const SR_MATH_NS::IVector3 coord = WaterGrid::GetBlockOf(point);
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
        simulationBlock.mass[WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z)] += static_cast<int32_t>(volume * static_cast<float_t>(WaterSimulation::UNIT));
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
                const SR_MATH_NS::IVector3 next = local + WaterGrid::DIRECTIONS[direction];
                if (next.x < 0 || next.y < 0 || next.z < 0 || next.x >= WaterBlock::SIZE || next.y >= WaterBlock::SIZE || next.z >= WaterBlock::SIZE) {
                    SR_UTILS_NS::FormatTo(info, "    {}: other block\n", directionNames[direction]);
                    continue;
                }
                const int32_t index = WaterGrid::BlockIndex(next.x, next.y, next.z);
                SR_UTILS_NS::FormatTo(info, "    {}: mass {} ground {} level {} height {} fluxBack {}\n", directionNames[direction],
                    pBlock->mass[index], pBlock->ground[index], m_simulation.GetPotential(*pBlock, index), pBlock->height[index],
                    pBlock->flux[static_cast<uint64_t>(index) * 6 + (direction ^ 1)]);
            }
        }

        return info;
    }

    /// ------------------------------------------ запросы ------------------------------------------

    float_t WaterSystem::GetLocalDepth(const Terrain& terrain, const SR_MATH_NS::FVector3& local) const {
        const SR_MATH_NS::IVector3 point = WaterGrid::GetNearestPoint(terrain, local);
        const SR_MATH_NS::IVector3 blockCoord = WaterGrid::GetBlockOf(point);

        const WaterBlock* pBlock = FindBlock(blockCoord);
        if (!pBlock) {
            return SR_WATER_NO_DEPTH;
        }

        const SR_MATH_NS::IVector3 inBlock = point - blockCoord * WaterBlock::SIZE;
        const int32_t index = WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z);

        /// Вода заливки и симуляции стоит на уровне своего источника, а не водоёма этого места
        if ((pBlock->isTouched || pBlock->isSimulated) && (pBlock->fill[index] > 0 || pBlock->surfaceLevel > 0.f)) {
            const float_t level = pBlock->fill[index] > 0 ? pBlock->level[index] : pBlock->surfaceLevel;
            return level - WaterGrid::Height(terrain, local);
        }

        const float_t depth = pBlock->depth[index];
        if (depth <= SR_WATER_NO_DEPTH * 0.5f) {
            return SR_WATER_NO_DEPTH;
        }

        /// Внутри клетки уровень водоёма постоянен: глубина меняется вдоль "вверх"
        const SR_MATH_NS::FVector3 up = terrain.GetLocalUpDirection(local);
        return depth + (WaterGrid::GetPointPosition(terrain, point) - local).Dot(up);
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
            const SR_MATH_NS::IVector3 blockCoord = WaterGrid::GetBlockOf(point);

            const WaterBlock* pBlock = FindBlock(blockCoord);
            if (!pBlock) {
                continue;
            }

            const SR_MATH_NS::IVector3 inBlock = point - blockCoord * WaterBlock::SIZE;
            const float_t fill = static_cast<float_t>(pBlock->fill[WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z)]) / 255.f;

            const float_t weight = (offset.x ? t.x : 1.f - t.x) * (offset.y ? t.y : 1.f - t.y) * (offset.z ? t.z : 1.f - t.z);
            result += fill * weight;
        }

        return result;
    }

    bool WaterSystem::FindSurfaceBelow(const Terrain& terrain, const SR_MATH_NS::FVector3& local, float_t distance, float_t& surface) const {
        const float_t voxelHeight = WaterGrid::GetVoxelHeight(terrain);
        const SR_MATH_NS::FVector3 up = terrain.GetLocalUpDirection(local);

        /// Шаг в полвокселя не пропускает клетку столба; первая мокрая сверху - верхняя
        for (float_t offset = 0.f; offset <= distance + voxelHeight; offset += voxelHeight * 0.5f) {
            const SR_MATH_NS::IVector3 point = WaterGrid::GetNearestPoint(terrain, local - up * offset);
            const SR_MATH_NS::IVector3 blockCoord = WaterGrid::GetBlockOf(point);
            const WaterBlock* pBlock = FindBlock(blockCoord);
            if (!pBlock) {
                continue;
            }

            const SR_MATH_NS::IVector3 inBlock = point - blockCoord * WaterBlock::SIZE;
            const int32_t index = WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z);
            if (pBlock->fill[index] == 0) {
                continue;
            }

            /// Уровень по заполненности, а не потенциал: под давлением потенциал выше поверхности
            surface = WaterGrid::GroundTop(pBlock->ground[index], pBlock->height[index], voxelHeight) +
                static_cast<float_t>(pBlock->fill[index]) / 255.f * voxelHeight;
            return true;
        }

        return false;
    }

    SR_MATH_NS::FVector3 WaterSystem::GetLocalFlow(const Terrain& terrain, const SR_MATH_NS::FVector3& local) const {
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        if (!pChunkGenerator) {
            return SR_MATH_NS::FVector3(0.f);
        }

        const SR_MATH_NS::FVector3 voxelSize = pChunkGenerator->GetVoxelSize();
        const SR_MATH_NS::FVector3 grid(local.x / voxelSize.x + 0.5f, local.y / voxelSize.y + 0.5f, local.z / voxelSize.z + 0.5f);
        const SR_MATH_NS::IVector3 base(
            static_cast<int32_t>(std::floor(grid.x)),
            static_cast<int32_t>(std::floor(grid.y)),
            static_cast<int32_t>(std::floor(grid.z))
        );
        const SR_MATH_NS::FVector3 t(grid.x - static_cast<float_t>(base.x), grid.y - static_cast<float_t>(base.y), grid.z - static_cast<float_t>(base.z));

        SR_MATH_NS::FVector3 flow(0.f);
        float_t wetWeight = 0.f;

        for (int32_t corner = 0; corner < 8; ++corner) {
            const SR_MATH_NS::IVector3 offset(corner & 1, (corner >> 1) & 1, (corner >> 2) & 1);
            const SR_MATH_NS::IVector3 point = base + offset;
            const SR_MATH_NS::IVector3 blockCoord = WaterGrid::GetBlockOf(point);

            const WaterBlock* pBlock = FindBlock(blockCoord);
            if (!pBlock) {
                continue;
            }

            const SR_MATH_NS::IVector3 inBlock = point - blockCoord * WaterBlock::SIZE;
            const int32_t index = WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z);
            if (pBlock->fill[index] == 0) {
                continue;
            }

            const float_t weight = (offset.x ? t.x : 1.f - t.x) * (offset.y ? t.y : 1.f - t.y) * (offset.z ? t.z : 1.f - t.z);
            const int8_t* pFlow = &pBlock->flow[static_cast<uint64_t>(index) * 3];
            flow += SR_MATH_NS::FVector3(pFlow[0], pFlow[1], pFlow[2]) * weight;
            wetWeight += weight;
        }

        if (wetWeight < 1e-4f) {
            return SR_MATH_NS::FVector3(0.f);
        }

        return flow * (SR_WATER_MAX_FLOW / 127.f / wetWeight);
    }

    SR_MATH_NS::FVector3 WaterSystem::GetFlowAt(const SR_MATH_NS::FVector3& position) const {
        Terrain* pTerrain = GetTerrain();
        if (!pTerrain) {
            return SR_MATH_NS::FVector3(0.f);
        }
        return GetLocalFlow(*pTerrain, pTerrain->ToTerrainSpace(position));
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

    /// ------------------------------------------ летящая вода ------------------------------------------

    SR_MATH_NS::FVector3 WaterSystem::GetProjectileGravity(const Terrain& terrain, const SR_MATH_NS::FVector3& position) const {
        const SR_MATH_NS::FVector3 gravity = SR_PTYPES_NS::GravityField::Sample(position + terrain.GetTerrainOrigin());
        if (gravity.Length() > 1e-4f) {
            return gravity;
        }
        return terrain.GetLocalUpDirection(position) * -WATER_PROJECTILE_GRAVITY;
    }

    bool WaterSystem::CollideProjectile(const Terrain& terrain, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, SR_MATH_NS::FVector3& hit, bool& isWaiting) const {
        const float_t step = std::max(WaterGrid::GetVoxelHeight(terrain) * 0.5f, 0.05f);
        const SR_MATH_NS::FVector3 path = to - from;
        const int32_t count = std::max(static_cast<int32_t>(std::ceil(path.Length() / step)), 1);

        for (int32_t i = 0; i <= count; ++i) {
            const SR_MATH_NS::FVector3 point = from + path * (static_cast<float_t>(i) / static_cast<float_t>(count));
            const SR_MATH_NS::IVector3 gridPoint = WaterGrid::GetNearestPoint(terrain, point);
            const SR_MATH_NS::IVector3 coord = WaterGrid::GetBlockOf(gridPoint);

            const WaterBlock* pBlock = FindBlock(coord);
            if (!pBlock) {
                /// Вне оболочки террейна грунта нет, а незагруженный блок в ней - неизвестность: капля ждёт его
                if (WaterGrid::IsBlockInTerrain(terrain, coord)) {
                    isWaiting = true;
                    return false;
                }
                continue;
            }

            const SR_MATH_NS::IVector3 inBlock = gridPoint - coord * WaterBlock::SIZE;
            const int32_t index = WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z);
            if (pBlock->ground[index] >= WATER_PROJECTILE_HIT || pBlock->fill[index] >= WATER_PROJECTILE_HIT) {
                hit = point;
                return true;
            }
        }

        return false;
    }

    void WaterSystem::FlyProjectiles(const Terrain& terrain, float_t dt) {
        m_projectileBlocks.clear();
        if (m_projectiles.GetProjectiles().empty()) {
            return;
        }

        const SR_MATH_NS::FVector3 voxelSize = WaterGrid::GetVoxelSize(terrain);
        const WaterProjectiles::GravityFunction gravity = [this, &terrain](const SR_MATH_NS::FVector3& position) {
            return GetProjectileGravity(terrain, position);
        };
        const WaterProjectiles::CollisionFunction collision = [this, &terrain](const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, SR_MATH_NS::FVector3& hit, bool& isWaiting) {
            return CollideProjectile(terrain, from, to, hit, isWaiting);
        };

        m_projectiles.Fly(dt, voxelSize.x * voxelSize.y * voxelSize.z, gravity, collision, m_landedProjectiles);

        for (auto&& projectile : m_projectiles.GetProjectiles()) {
            m_projectileBlocks.emplace_back(WaterGrid::GetBlockOf(WaterGrid::GetNearestPoint(terrain, projectile.position)));
        }
        for (auto&& projectile : m_landedProjectiles) {
            m_projectileBlocks.emplace_back(WaterGrid::GetBlockOf(WaterGrid::GetNearestPoint(terrain, projectile.position)));
        }
    }

    bool WaterSystem::InsertProjectile(const Terrain& terrain, const WaterProjectile& projectile) {
        const SR_MATH_NS::FVector3 voxelSize = WaterGrid::GetVoxelSize(terrain);
        const float_t radius = WaterProjectiles::GetRadius(projectile.mass, voxelSize.x * voxelSize.y * voxelSize.z);
        const float_t voxel = std::max(std::min({ voxelSize.x, voxelSize.y, voxelSize.z }), 1e-3f);

        /// Масса встаёт в клетки шара, лежащего на месте удара: в одной клетке она сжалась бы давлением и ударила фонтаном
        const SR_MATH_NS::FVector3 up = terrain.GetLocalUpDirection(projectile.position);
        const SR_MATH_NS::FVector3 center = projectile.position + up * radius;
        const SR_MATH_NS::IVector3 centerPoint = WaterGrid::GetNearestPoint(terrain, center);
        const int32_t reach = static_cast<int32_t>(std::ceil(radius / voxel)) + 1;

        auto&& isFree = [this](const SR_MATH_NS::IVector3& point) {
            const SR_MATH_NS::IVector3 coord = WaterGrid::GetBlockOf(point);
            const WaterBlock* pBlock = FindBlock(coord);
            if (!pBlock) {
                return false;
            }
            const SR_MATH_NS::IVector3 inBlock = point - coord * WaterBlock::SIZE;
            return pBlock->ground[WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z)] < WATER_PROJECTILE_HIT;
        };

        m_landingPoints.clear();
        for (int32_t z = -reach; z <= reach; ++z) {
            for (int32_t y = -reach; y <= reach; ++y) {
                for (int32_t x = -reach; x <= reach; ++x) {
                    const SR_MATH_NS::IVector3 point = centerPoint + SR_MATH_NS::IVector3(x, y, z);
                    if ((WaterGrid::GetPointPosition(terrain, point) - center).Length() <= radius + voxel * 0.5f && isFree(point)) {
                        m_landingPoints.emplace_back(point);
                    }
                }
            }
        }

        if (m_landingPoints.empty()) {
            const SR_MATH_NS::IVector3 point = WaterGrid::GetNearestPoint(terrain, projectile.position + up * (voxel * 0.5f));
            if (isFree(point)) {
                m_landingPoints.emplace_back(point);
            }
        }

        if (m_landingPoints.empty()) {
            return false;
        }

        const int64_t count = static_cast<int64_t>(m_landingPoints.size());
        const int64_t share = projectile.mass / count;
        const int64_t remainder = projectile.mass - share * count;

        for (uint64_t i = 0; i < m_landingPoints.size(); ++i) {
            const SR_MATH_NS::IVector3 point = m_landingPoints[i];
            const SR_MATH_NS::IVector3 coord = WaterGrid::GetBlockOf(point);
            WaterBlock* pBlock = FindMutableBlock(coord);

            if (!m_simulation.FindBlock(coord)) {
                pBlock->isSimulated = true;
                pBlock->isFlooded = true;
                ActivateSimulationBlock(*pBlock);
            }

            auto&& simulationBlock = m_simulation.Activate(coord);
            const SR_MATH_NS::IVector3 inBlock = point - coord * WaterBlock::SIZE;
            simulationBlock.mass[WaterGrid::BlockIndex(inBlock.x, inBlock.y, inBlock.z)] += static_cast<int32_t>(share + (i == 0 ? remainder : 0));
            m_simulation.WakeAround(coord);
        }

        return true;
    }

    void WaterSystem::LandProjectiles(const Terrain& terrain) {
        if (m_landedProjectiles.empty()) {
            return;
        }

        if (!m_simulate) {
            m_landedProjectiles.clear();
            return;
        }

        SR_TRACY_ZONE;

        const SR_MATH_NS::FVector3 voxelSize = WaterGrid::GetVoxelSize(terrain);
        const double_t cellVolume = static_cast<double_t>(voxelSize.x) * voxelSize.y * voxelSize.z;

        for (auto&& projectile : m_landedProjectiles) {
            if (!InsertProjectile(terrain, projectile)) {
                m_projectiles.Return(projectile);
                continue;
            }

            const double_t volume = static_cast<double_t>(projectile.mass) / static_cast<double_t>(WaterSimulation::UNIT) * cellVolume;
            const float_t count = std::min(static_cast<float_t>(volume) * m_splashRate, WATER_SPLASH_BURST_MAX);
            m_splashes.Burst(terrain, projectile.position, static_cast<uint32_t>(count));
        }

        m_landedProjectiles.clear();
    }

    /// ------------------------------------------ сохранение ------------------------------------------

    void WaterSystem::WriteState(SR_HTYPES_NS::Marshal& marshal) {
        SR_TRACY_ZONE;

        /// Обмен тика с водоёмами доходит до них только в его применении, а масса упавших капель - в сетку
        if (Terrain* pTerrain = GetTerrain()) {
            FinishSimulationTick(*pTerrain);
            LandProjectiles(*pTerrain);
        }

        WaterStore store = m_store;
        if (m_simulate) {
            for (auto&& [coord, pBlock] : m_blocks) {
                if (IsStoredWater(*pBlock)) {
                    GetBlockMass(*pBlock, m_storeMass);
                    GetBlockLakes(*pBlock, m_storeLakes);
                    store.Store(coord, m_storeMass, m_storeLakes);
                }
            }
        }

        marshal.Write<uint32_t>(WATER_STATE_VERSION);
        store.Save(marshal);
        m_lakes.Save(marshal);
        m_projectiles.Save(marshal);
    }

    bool WaterSystem::ReadState(SR_HTYPES_NS::Marshal& marshal) {
        SR_TRACY_ZONE;

        Terrain* pTerrain = GetTerrain();
        if (!pTerrain) {
            SR_ERROR("WaterSystem::ReadState() : terrain is not found!");
            return false;
        }

        if (marshal.Size() < marshal.GetPosition() + sizeof(uint32_t)) {
            SR_ERROR("WaterSystem::ReadState() : state is empty!");
            return false;
        }

        /// Версия 1 - без летящей воды
        const uint32_t version = marshal.Read<uint32_t>();
        if (version < 1 || version > WATER_STATE_VERSION) {
            SR_ERROR("WaterSystem::ReadState() : unsupported state version {}, expected 1..{}!", version, WATER_STATE_VERSION);
            return false;
        }

        WaterStore store;
        if (!store.Load(marshal)) {
            SR_ERROR("WaterSystem::ReadState() : blocks are corrupted!");
            return false;
        }

        FinishSimulationTick(*pTerrain);

        if (!m_lakes.Load(marshal)) {
            SR_ERROR("WaterSystem::ReadState() : lakes are corrupted!");
            return false;
        }

        m_landedProjectiles.clear();
        if (version < 2) {
            m_projectiles.Clear();
        }
        else if (!m_projectiles.Load(marshal)) {
            SR_ERROR("WaterSystem::ReadState() : flying water is corrupted!");
            return false;
        }

        m_store = std::move(store);

        /// Блоки загрузятся заново: блок симуляции - из хранилища, остальные - по террейну
        m_simulation.Clear();
        m_blocks.clear();
        m_dirtyBlocks.clear();
        m_simulationTime = 0.f;
        m_lakeApplyTime = 0.f;
        m_isFloodDirty = true;
        m_surface.MarkBlocksDirty();
        m_surface.UpdateLakes(m_lakes);

        return true;
    }

    SR_UTILS_NS::String WaterSystem::SaveState() {
        SR_HTYPES_NS::Marshal marshal;
        WriteState(marshal);
        return marshal.ToBase64();
    }

    bool WaterSystem::LoadState(const SR_UTILS_NS::String& state) {
        auto&& marshal = SR_HTYPES_NS::Marshal::LoadFromBase64(state);
        return ReadState(marshal);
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

        const float_t groundTop = WaterGrid::GroundTop(ground, height, voxelHeight);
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

    SR_UTILS_NS::String WaterSystem::GetBlockInfo(const SR_MATH_NS::FVector3& position) const {
        Terrain* pTerrain = GetTerrain();
        if (!pTerrain) {
            return "no terrain";
        }

        const SR_MATH_NS::IVector3 coord = WaterGrid::GetBlockOf(WaterGrid::GetNearestPoint(*pTerrain, pTerrain->ToTerrainSpace(position)));
        const WaterBlock* pBlock = FindBlock(coord);
        if (!pBlock) {
            return SR_FORMAT("block {} {} {}: not loaded", coord.x, coord.y, coord.z);
        }

        const SR_MATH_NS::IVector3 neighbours[] = {
            coord, coord + SR_MATH_NS::IVector3(1, 0, 0), coord - SR_MATH_NS::IVector3(1, 0, 0), coord + SR_MATH_NS::IVector3(0, 1, 0),
            coord - SR_MATH_NS::IVector3(0, 1, 0), coord + SR_MATH_NS::IVector3(0, 0, 1), coord - SR_MATH_NS::IVector3(0, 0, 1)
        };

        SR_UTILS_NS::String info;
        for (auto&& neighbour : neighbours) {
            const WaterBlock* pNeighbour = FindBlock(neighbour);
            if (!pNeighbour) {
                SR_UTILS_NS::FormatTo(info, "block {} {} {}: not loaded\n", neighbour.x, neighbour.y, neighbour.z);
                continue;
            }

            SR_UTILS_NS::FormatTo(info, "block {} {} {}: touched {} simulated {} active {} flooded {} surface {} water {} zone {} lakes {} level {} version {}\n",
                neighbour.x, neighbour.y, neighbour.z, pNeighbour->isTouched, pNeighbour->isSimulated, m_simulation.FindBlock(neighbour) != nullptr,
                pNeighbour->isFlooded, pNeighbour->hasSurface, pNeighbour->hasWater, pNeighbour->hasZoneWater, pNeighbour->hasLakes,
                pNeighbour->surfaceLevel, pNeighbour->version);
            SR_UTILS_NS::FormatTo(info, "    {}\n", m_meshes.GetInfo(neighbour));
        }
        SR_UTILS_NS::FormatTo(info, "flood dirty {} ready {}\n", m_isFloodDirty, IsFloodReady(*pTerrain));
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
            m_surface.UpdateLakes(m_lakes);
        }
    }

    void WaterSystem::SurveyLakes(Terrain& terrain) {
        for (auto&& [id, lake] : m_lakes.GetLakes()) {
            /// Упавший запрос плотности не вызывает onReady: без повтора обмер ждал бы его блок вечно
            const uint64_t queued = lake.surveyQueue.size();
            for (auto&& coord : lake.surveyRequested) {
                if (!m_queries.IsPending(coord)) {
                    lake.surveyQueue.emplace_back(coord);
                }
            }
            for (uint64_t i = queued; i < lake.surveyQueue.size(); ++i) {
                lake.surveyRequested.erase(lake.surveyQueue[i]);
            }

            while (!lake.surveyQueue.empty()) {
                const SR_MATH_NS::IVector3 coord = lake.surveyQueue.back();

                if (const WaterBlock* pBlock = FindBlock(coord)) {
                    lake.surveyQueue.pop_back();
                    SurveyLoadedBlock(terrain, lake, *pBlock);
                    continue;
                }

                /// Вне оболочки террейна блок не запрашивается: воды водоёма там нет
                if (!WaterGrid::IsBlockInTerrain(terrain, coord)) {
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
        const SR_MATH_NS::FVector3 voxelSize = WaterGrid::GetVoxelSize(terrain);
        const float_t voxelHeight = std::max(voxelSize.y, 0.001f);
        const float_t area = voxelSize.x * voxelSize.z;

        bool hasWater = false;
        if (block.hasLakes) {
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
                        const uint8_t ground = WaterGrid::QuantizeGround(result.pDensity[queryIndex], isoLevel, voxelHeight);
                        const float_t height = WaterGrid::Height(terrain, WaterGrid::GetPointPosition(terrain, origin + SR_MATH_NS::IVector3(x, y, z)));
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

        const float_t voxelHeight = WaterGrid::GetVoxelHeight(terrain);
        const uint32_t lakeId = lake.id;

        m_lakeJobsCount = 0;
        for (auto&& [coord, pBlock] : m_blocks) {
            if (!pBlock->hasLakes) {
                continue;
            }

            if (m_lakeJobsCount >= m_lakeJobs.size()) {
                m_lakeJobs.emplace_back();
            }

            auto&& job = m_lakeJobs[m_lakeJobsCount++];
            job.pBlock = pBlock.Get();
            job.pSimulationBlock = nullptr;
            job.isNewSimulation = false;
        }

        /// Блоки независимы: их точки считают помощники рабочего потока, а симуляцию и номера версий - по порядку
        const SR_HTYPES_NS::Function<void(uint32_t)> applyToBlock = [this, lakeId, delta, voxelHeight](uint32_t i) {
            ApplyLakeLevelToBlock(m_lakeJobs[i], lakeId, delta, voxelHeight);
        };
        RunParallel(m_lakeJobsCount, applyToBlock);

        for (uint32_t i = 0; i < m_lakeJobsCount; ++i) {
            auto&& job = m_lakeJobs[i];
            if (!job.hasLakePoints) {
                continue;
            }

            WaterBlock& block = *job.pBlock;
            block.version = ++m_nextVersion;

            if (block.isSimulated) {
                job.isNewSimulation = !m_simulation.FindBlock(block.coord);
                job.pSimulationBlock = &m_simulation.Activate(block.coord);
            }
            else if (block.isTouched) {
                m_isFloodDirty = true;
            }
        }

        const SR_HTYPES_NS::Function<void(uint32_t)> applyToSimulation = [this, lakeId](uint32_t i) {
            if (m_lakeJobs[i].pSimulationBlock) {
                ApplyLakeLevelToSimulation(m_lakeJobs[i], lakeId);
            }
        };
        RunParallel(m_lakeJobsCount, applyToSimulation);

        for (uint32_t i = 0; i < m_lakeJobsCount; ++i) {
            auto&& job = m_lakeJobs[i];
            if (!job.pSimulationBlock) {
                continue;
            }

            /// Пока блок в симуляции, его масса - там
            if (job.isNewSimulation) {
                job.pBlock->sleepingMass.Reset();
            }
            m_simulation.WakeAround(job.pBlock->coord);
        }

        m_surface.MarkBlocksDirty();
    }

    void WaterSystem::ApplyLakeLevelToBlock(LakeJob& job, uint32_t lakeId, float_t delta, float_t voxelHeight) const {
        WaterBlock& block = *job.pBlock;
        const float_t halfVoxel = voxelHeight * 0.5f;

        job.points.clear();
        job.lostSources.clear();
        job.hasLakePoints = false;

        /// Воду блока с правками считает заливка, блока симуляции - симуляция: у них меняются только источники
        const bool keepsFlood = block.isTouched || block.isSimulated;

        /// Заполненность и источник зависят от глубины только у поверхности: глубже полувокселя клетка залита
        /// целиком, выше его - сухая
        for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
            if (block.lake[index] != lakeId || block.depth[index] <= SR_WATER_NO_DEPTH * 0.5f) {
                continue;
            }

            const float_t depth = block.depth[index] - delta;
            if (depth < halfVoxel && block.depth[index] > -halfVoxel) {
                job.points.emplace_back(index);
            }

            block.depth[index] = depth;
            if (!keepsFlood) {
                block.level[index] = block.height[index] + depth;
            }
            job.hasLakePoints = true;
        }

        if (!job.hasLakePoints) {
            return;
        }

        const bool hadWater = block.hasWater;
        const bool hadZoneWater = block.hasZoneWater;
        if (!keepsFlood) {
            block.hasWater = false;
        }
        block.hasZoneWater = false;

        for (auto&& index : job.points) {
            const bool wasSource = block.source[index] != 0;
            UpdatePointWater(block, index, voxelHeight, keepsFlood);
            if (wasSource && block.source[index] == 0) {
                job.lostSources.emplace_back(index);
            }
        }

        /// Точки вне полосы у поверхности не изменились: вода и пустота водоёма, не найденные в полосе, остались у них
        if (!block.hasZoneWater && hadZoneWater) {
            for (int32_t index = 0; index < WaterBlock::VOLUME && !block.hasZoneWater; ++index) {
                block.hasZoneWater = block.inside[index] != 0 && WaterGrid::CellFill(block.ground[index], block.depth[index], voxelHeight) > 0;
            }
        }
        if (!keepsFlood && !block.hasWater && hadWater) {
            for (int32_t index = 0; index < WaterBlock::VOLUME && !block.hasWater; ++index) {
                block.hasWater = block.fill[index] > 0;
            }
        }
    }

    void WaterSystem::ApplyLakeLevelToSimulation(LakeJob& job, uint32_t lakeId) const {
        const WaterBlock& block = *job.pBlock;
        auto&& simulationBlock = *job.pSimulationBlock;

        if (job.isNewSimulation) {
            FillSimulationBlock(block, simulationBlock, true);
        }
        else {
            /// У активного блока меняются только уровни резервуаров: грунт и масса остаются в симуляции
            for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
                if (block.lake[index] == lakeId) {
                    simulationBlock.reservoirLevel[index] = block.source[index] != 0 ? block.height[index] + block.depth[index] : WaterSimulation::NO_RESERVOIR;
                }
            }
        }

        /// Вода водоёма выше его нового уровня ушла вместе с объёмом, который его опустил
        for (auto&& index : job.lostSources) {
            simulationBlock.mass[index] = 0;
        }
    }

    /// ------------------------------------------ под водой ------------------------------------------

    void WaterSystem::UpdateUnderwater(Terrain& terrain) {
        const SR_MATH_NS::FVector3 observer = terrain.GetObserver().position;
        const float_t depth = GetLocalDepth(terrain, observer);
        const bool isUnderwater = depth > 0.f && GetLocalFill(terrain, observer) > 0.f;

        /// Камера над самой поверхностью: ближняя плоскость уже под водой, линию раздела рисует шейдер толщи. Глубина
        /// камеры - от воды под ней: у сухой точки она считается от уровня блока или водоёма этого места, и над водой
        /// симуляции линия раздела легла бы на чужой высоте
        bool isNearSurface = isUnderwater;
        float_t cameraDepth = depth;
        float_t surface = 0.f;
        if (!isUnderwater && FindSurfaceBelow(terrain, observer, WATER_CAMERA_SURFACE_MARGIN, surface)) {
            cameraDepth = std::min(surface - WaterGrid::Height(terrain, observer), 0.f);
            isNearSurface = cameraDepth > -WATER_CAMERA_SURFACE_MARGIN;
        }

        SR_GRAPH_NS::ShaderGlobals::Instance().SetVector(WATER_CAMERA_NAME, isNearSurface ? 1.f : 0.f, isNearSurface ? cameraDepth : 0.f, 0.f, 0.f);

        m_isCameraUnderwater = isUnderwater;
        m_underwater.Update(terrain, m_underwaterMaterial, m_underwaterLayer, observer, isNearSurface);
    }
}

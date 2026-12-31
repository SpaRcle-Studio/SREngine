//
// Created by Monika on 24.12.2026.
//

#include <Engine/Navigation/NavigationSystem.h>
#include <Engine/Navigation/NavLink.h>
#include <Engine/Navigation/NavModifierVolume.h>
#include <Engine/World/Terrain.h>

#include <Graphics/Render/RenderScene.h>
#include <Graphics/Types/Camera.h>

#include <Physics/CharacterController.h>
#include <Physics/CollisionShape.h>
#include <Physics/PhysicsScene.h>

#include <Utils/DebugDraw.h>
#include <Utils/ECS/GameObject.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/World/Scene.h>

#include <Codegen/NavigationSystem.generated.hpp>

namespace SR_CORE_NS {
    /// Оставляет тайлу 4096 полигонов: слоты тайлов и полигоны делят 22 бита ссылки
    static constexpr uint32_t SR_NAV_MIN_TILES_WITHOUT_TERRAIN = 1024;

    NavigationSystem::~NavigationSystem() {
        Shutdown();
    }

    void NavigationSystem::OnEnable() {
        Register();
        Super::OnEnable();
    }

    void NavigationSystem::OnDisable() {
        Shutdown();
        Unregister();
        Super::OnDisable();
    }

    void NavigationSystem::OnDestroy() {
        Shutdown();
        Unregister();
        Super::OnDestroy();
    }

    void NavigationSystem::OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
        Super::OnOriginShifted(delta);

        m_controllerPositions.clear();

        /// С террейном якорь отсчитывается от начала его координат: трансформы уже сдвинуты, запросы до следующего
        /// Update должны видеть новый якорь
        if (m_hasTerrain) {
            for (auto&& pState : { m_pActive, m_pPending }) {
                if (pState) {
                    UpdateAnchor(*pState);
                }
            }
            return;
        }

        for (auto&& pState : { m_pActive, m_pPending }) {
            if (pState) {
                pState->region.SetAnchorPosition(pState->region.GetAnchorPosition() - delta);
            }
        }
    }

    NavigationSystem* NavigationSystem::Find(const SR_WORLD_NS::Scene* pScene) {
        return pScene ? pScene->GetActiveComponent<NavigationSystem>() : nullptr;
    }

    void NavigationSystem::Update(float_t dt) {
        SR_TRACY_ZONE;

        Super::Update(dt);

        if (!IsWorking()) {
            Shutdown();
            return;
        }

        if (!m_pActive && !Init()) {
            return;
        }

        m_time += static_cast<double_t>(dt);
        ++m_frame;

        UpdateReanchor();

        for (auto&& pState : { m_pActive, m_pPending }) {
            if (pState) {
                UpdateAnchor(*pState);
                pState->observer = GetObserverLocal(*pState);
                UpdateBand(*pState);
            }
        }

        CollectChanges();
        ApplyResults();

        for (auto&& pState : { m_pActive, m_pPending }) {
            if (pState) {
                UpdateTiles(*pState);
            }
        }

        ScheduleBuilds();
        UpdateAgents(dt);
        UpdateDebug();
        UpdateStatistics();
    }

    bool NavigationSystem::IsWorking() const {
        auto&& pScene = TryGetScene();
        if (!pScene || !IsActive()) {
            return false;
        }

        if (Find(pScene) != this) {
            if (!m_isDuplicateWarned) {
                SR_WARN("NavigationSystem::IsWorking() : the scene already has a navigation system, the one on '{}' does not work",
                    GetGameObject() ? GetGameObject()->GetName().c_str() : ""
                );
                m_isDuplicateWarned = true;
            }
            return false;
        }

        return pScene->IsPlayingMode() || m_editorPreview;
    }

    bool NavigationSystem::Init() {
        SR_TRACY_ZONE;

        if (!m_pSettings) {
            m_pSettings = CoreResLoader::Load<SR_NAVIGATION_NS::NavigationSettings>(m_settingsPath.ToStringView());
            if (!m_pSettings) {
                SR_ERROR("NavigationSystem::Init() : failed to load navigation settings '{}'!", m_settingsPath.ToStringView());
                return false;
            }
            m_pSettings->AddUsePoint();
        }

        auto&& pTerrain = GetTerrain();
        m_hasTerrain = pTerrain != nullptr;
        m_isSphere = pTerrain && pTerrain->GetShape() == TerrainShape::Sphere;

        const SR_MATH_NS::FVector3 anchorTerrain = m_isSphere ? pTerrain->GetObserver().position : SR_MATH_NS::FVector3::Zero();
        m_pActive = CreateRegion(anchorTerrain);
        if (!m_pActive) {
            return false;
        }

        m_lastBuildTimeMs = 0.f;
        m_maxBuildTimeMs = 0.f;
        m_reanchorsCount = 0;

        if (pTerrain && pTerrain->GetChunkGenerator()) {
            m_terrainRevision = pTerrain->GetChunkGenerator()->GetSurfaceRevision();
        }

        if (auto&& pPhysicsScene = dynamic_cast<SR_PHYSICS_NS::PhysicsScene*>(GetScene()->GetModule("Physics"))) {
            m_staticRevision = pPhysicsScene->GetStaticRevision();
        }

        SR_LOG("NavigationSystem::Init() : navigation is initialized, agent types: {}, terrain: {}, sphere: {}",
            m_pActive->region.GetAgentTypeCount(), m_hasTerrain, m_isSphere
        );

        return true;
    }

    void NavigationSystem::Shutdown() {
        if (!m_pActive && !m_pPending && !m_pSettings) {
            return;
        }

        m_worker.Stop();
        m_results.clear();

        DestroyRegion(m_pActive);
        DestroyRegion(m_pPending);
        m_isReanchoring = false;

        if (m_pSettings) {
            m_pSettings->RemoveUsePoint();
            m_pSettings = nullptr;
        }
    }

    NavigationSystem::RegionState* NavigationSystem::CreateRegion(const SR_MATH_NS::FVector3& anchorTerrain) {
        SR_TRACY_ZONE;

        auto&& pTerrain = GetTerrain();

        auto&& pState = new RegionState();
        pState->anchorTerrain = anchorTerrain;
        pState->up = pTerrain ? pTerrain->GetLocalUpDirection(anchorTerrain) : SR_MATH_NS::FVector3(0.f, 1.f, 0.f);

        const SR_MATH_NS::FVector3 axisY(0.f, 1.f, 0.f);
        const SR_MATH_NS::Quaternion rotation = pState->up.Dot(axisY) > 1.f - 1e-6f
            ? SR_MATH_NS::Quaternion::Identity()
            : SR_MATH_NS::Quaternion::FromToRotation(axisY, pState->up);
        pState->inverseRotation = rotation.Inverse();

        const SR_MATH_NS::FVector3 anchorPosition = pTerrain ? pTerrain->GetTerrainOrigin() + anchorTerrain : SR_MATH_NS::FVector3::Zero();

        /// Слоты тайлов - на квадрат зоны с запасом выгрузки: биты ссылки, не занятые тайлами, идут на полигоны тайла
        float_t minTileSize = SR_FLOAT_MAX;
        for (auto&& agentType : m_pSettings->agentTypes) {
            minTileSize = SR_MIN(minTileSize, SR_NAVIGATION_NS::NavTileBuilder::GetTileWorldSize(agentType));
        }
        const auto tilesPerSide = static_cast<uint32_t>(std::ceil(2.f * (m_radius + m_unloadMargin) / SR_MAX(minTileSize, 1.f))) + 2;
        /// Число агентов со своими зонами заранее неизвестно
        const uint32_t minTiles = pTerrain ? 64u : SR_NAV_MIN_TILES_WITHOUT_TERRAIN;
        const uint32_t maxTiles = SR_MAX(tilesPerSide * tilesPerSide + m_maxBuildsInFlight, minTiles);
        if (maxTiles > 4096) {
            SR_WARN("NavigationSystem::CreateRegion() : radius {} needs {} tiles of {} m, polygons per tile are limited by {}: decrease the radius or increase tileSize",
                m_radius, maxTiles, minTileSize, maxTiles > (1u << 20) ? 0u : (1u << 22) / maxTiles
            );
        }

        if (!pState->region.Init(m_pSettings->agentTypes, m_pSettings->areaTypes, anchorPosition, rotation, maxTiles)) {
            SR_ERROR("NavigationSystem::CreateRegion() : failed to create a navigation region!");
            delete pState;
            return nullptr;
        }

        /// Общий на все системы: по поколению агент отличает и регион другой системы
        static std::atomic<uint64_t> generationCounter = 0;
        pState->generation = ++generationCounter;
        pState->maxTiles = maxTiles;
        pState->tiles.resize(pState->region.GetAgentTypeCount());
        pState->debugAnchor = anchorPosition;

        return pState;
    }

    void NavigationSystem::DestroyRegion(RegionState*& pState) {
        if (!pState) {
            return;
        }

        for (auto&& tiles : pState->tiles) {
            for (auto&& [key, tile] : tiles) {
                RemoveTileDebug(tile);
            }
        }

        m_worker.Cancel(pState->generation);
        delete pState;
        pState = nullptr;
    }

    Terrain* NavigationSystem::GetTerrain() const {
        auto&& pGameObject = GetGameObject();
        if (!pGameObject) {
            return nullptr;
        }
        return pGameObject->GetComponent<Terrain>().Get();
    }

    SR_MATH_NS::FVector3 NavigationSystem::GetObserverLocal(const RegionState& state) const {
        if (auto&& pTerrain = GetTerrain()) {
            return state.inverseRotation * (pTerrain->GetObserver().position - state.anchorTerrain);
        }

        auto&& pScene = GetScene();

        SR_GTYPES_NS::Camera::Ptr pCamera;
        if (auto&& pRenderScene = dynamic_cast<SR_GRAPH_NS::RenderScene*>(pScene->GetModule("Render"))) {
            pCamera = pScene->IsEditorMode() ? pRenderScene->GetMainCamera() : pRenderScene->GetGameCamera();
            if (!pCamera) {
                pCamera = pRenderScene->GetMainCamera();
            }
        }

        return pCamera ? state.region.ToLocal(pCamera->GetPosition()) : state.observer;
    }

    void NavigationSystem::UpdateReanchor() {
        auto&& pTerrain = GetTerrain();
        if (!m_isSphere || !pTerrain) {
            return;
        }

        const SR_MATH_NS::FVector3 observer = pTerrain->GetObserver().position;
        const SR_MATH_NS::FVector3 up = pTerrain->GetLocalUpDirection(observer);
        const float_t minCos = SR_COS(m_reanchorAngle * static_cast<float_t>(SR_MATH_NS::Deg2Rad));
        const float_t pendingMinCos = SR_COS(2.f * m_reanchorAngle * static_cast<float_t>(SR_MATH_NS::Deg2Rad));

        /// Наблюдатель ушёл и от нового якоря, пока регион строился: его тайлы уже не те, что нужны.
        /// Порог вдвое больше порога активного региона
        if (m_pPending && m_pPending->up.Dot(up) < pendingMinCos) {
            DestroyRegion(m_pPending);
        }

        if (m_pPending && IsRegionCovered(*m_pPending)) {
            DestroyRegion(m_pActive);
            m_pActive = m_pPending;
            m_pPending = nullptr;
            ++m_reanchorsCount;

            for (auto&& tiles : m_pActive->tiles) {
                for (auto&& [key, tile] : tiles) {
                    tile.isDebugDirty = true;
                }
            }
        }

        if (!m_pPending && m_pActive->up.Dot(up) < minCos) {
            m_pPending = CreateRegion(observer);
        }

        m_isReanchoring = m_pPending != nullptr;
    }

    bool NavigationSystem::IsRegionCovered(const RegionState& state) {
        bool hasBuilt = false;

        for (auto&& tiles : state.tiles) {
            for (auto&& [key, tile] : tiles) {
                if (!tile.isWanted) {
                    continue;
                }

                if (!tile.isBuilt && !tile.isWaitingTerrain && tile.failures == 0) {
                    return false;
                }

                hasBuilt |= tile.isBuilt;
            }
        }

        return hasBuilt;
    }

    void NavigationSystem::UpdateAnchor(RegionState& state) {
        if (m_hasTerrain) {
            if (auto&& pTerrain = GetTerrain()) {
                state.region.SetAnchorPosition(pTerrain->GetTerrainOrigin() + state.anchorTerrain);
            }
        }
    }

    void NavigationSystem::UpdateBand(RegionState& state) {
        /// Высота области тайла привязана к шагу, а не к наблюдателю. Полоса меняется, только когда наблюдатель ушёл
        /// от её середины дальше шага
        const float_t step = SR_MAX(m_verticalRange * 0.5f, 1.f);
        if (state.isBandValid && SR_ABS(state.observer.y - state.bandCenter) <= step) {
            return;
        }

        const float_t bandCenter = std::floor(state.observer.y / step) * step + step * 0.5f;
        if (state.isBandValid && SR_EQUALS(bandCenter, state.bandCenter)) {
            return;
        }

        state.bandCenter = bandCenter;

        if (state.isBandValid) {
            MarkAllDirty(state);
        }

        state.isBandValid = true;
    }

    void NavigationSystem::CollectChanges() {
        SR_TRACY_ZONE;

        if (auto&& pTerrain = GetTerrain()) {
            if (auto&& pGenerator = pTerrain->GetChunkGenerator()) {
                const bool isComplete = pGenerator->ForEachSurfaceChangeSince(m_terrainRevision, [this](const SR_MATH_NS::AABB& bounds) {
                    for (auto&& pState : { m_pActive, m_pPending }) {
                        if (pState) {
                            MarkDirty(*pState, TransformBounds(bounds, pState->anchorTerrain, pState->inverseRotation, SR_MATH_NS::FVector3::Zero()));
                        }
                    }
                });

                if (!isComplete) {
                    for (auto&& pState : { m_pActive, m_pPending }) {
                        if (pState) {
                            MarkAllDirty(*pState);
                        }
                    }
                }

                m_terrainRevision = pGenerator->GetSurfaceRevision();
            }
        }

        if (auto&& pPhysicsScene = dynamic_cast<SR_PHYSICS_NS::PhysicsScene*>(GetScene()->GetModule("Physics"))) {
            const bool isComplete = pPhysicsScene->ForEachStaticChangeSince(m_staticRevision, [this](const SR_MATH_NS::AABB& bounds) {
                for (auto&& pState : { m_pActive, m_pPending }) {
                    if (pState) {
                        auto&& region = pState->region;
                        MarkDirty(*pState, TransformBounds(bounds, region.GetAnchorPosition(), pState->inverseRotation, SR_MATH_NS::FVector3::Zero()));
                    }
                }
            });

            if (!isComplete) {
                for (auto&& pState : { m_pActive, m_pPending }) {
                    if (pState) {
                        MarkAllDirty(*pState);
                    }
                }
            }

            m_staticRevision = pPhysicsScene->GetStaticRevision();
        }

        CollectSourceChanges();
    }

    void NavigationSystem::ReleaseAgent(NavAgent& agent) {
        if (m_pActive) {
            agent.ReleaseRequests(m_pActive->region, m_pActive->generation);
        }
    }

    void NavigationSystem::MarkWorldDirty(const SR_MATH_NS::AABB& worldBounds) {
        for (auto&& pState : { m_pActive, m_pPending }) {
            if (pState) {
                MarkDirty(*pState, TransformBounds(worldBounds, pState->region.GetAnchorPosition(), pState->inverseRotation, SR_MATH_NS::FVector3::Zero()));
            }
        }
    }

    void NavigationSystem::CollectSourceChanges() {
        auto&& pScene = GetScene();

        /// Сдвиг FloatingOrigin двигает и объект, и его применённую геометрию: совпавшая геометрия сетку не перестраивает
        auto&& isSamePoint = [](const SR_MATH_NS::FVector3& a, const SR_MATH_NS::FVector3& b) {
            return SR_EQUALS_T(a.x, b.x, 1e-3f) && SR_EQUALS_T(a.y, b.y, 1e-3f) && SR_EQUALS_T(a.z, b.z, 1e-3f);
        };

        for (auto&& pComponent : pScene->GetActiveComponents<NavModifierVolume>()) {
            auto&& pVolume = static_cast<NavModifierVolume*>(pComponent);
            if (pVolume->m_isDirty || pVolume->m_isPropertiesDirty) {
                std::array<SR_MATH_NS::FVector3, 8> corners;
                pVolume->GetWorldCorners(corners);

                bool isChanged = pVolume->m_isPropertiesDirty || !pVolume->m_hasAppliedBounds;
                for (SR_UTILS_NS::SizeType i = 0; i < corners.size() && !isChanged; ++i) {
                    isChanged = !isSamePoint(corners[i], pVolume->m_appliedCorners[i]);
                }

                if (isChanged) {
                    pVolume->m_appliedCorners = corners;
                    MarkSourceBounds(pVolume->GetWorldBounds(), pVolume->m_appliedBounds, pVolume->m_hasAppliedBounds);
                }

                pVolume->m_isDirty = false;
                pVolume->m_isPropertiesDirty = false;
            }

            if (!pVolume->m_isPassableDirty) {
                continue;
            }
            pVolume->m_isPassableDirty = false;

            for (auto&& pState : { m_pActive, m_pPending }) {
                SR_NAVIGATION_NS::NavConvexVolume volume;
                if (!pState || !GetLocalVolume(*pState, *pVolume, volume)) {
                    continue;
                }

                /// Полигоны области по умолчанию Recast не режет по границе объёма: закрылось бы больше объёма
                if (!pVolume->m_isPassable && volume.area == pState->region.GetDefaultArea() && !pVolume->m_isDefaultAreaWarned) {
                    SR_WARN("NavigationSystem::CollectSourceChanges() : volume '{}' is closed with the default area type '{}', give it an area type of its own",
                        pVolume->GetGameObject() ? pVolume->GetGameObject()->GetName().c_str() : "", pVolume->m_areaType.c_str()
                    );
                    pVolume->m_isDefaultAreaWarned = true;
                }

                pState->region.SetVolumePassable(volume, pVolume->m_isPassable);
            }
        }

        for (auto&& pComponent : pScene->GetActiveComponents<NavLink>()) {
            auto&& pLink = static_cast<NavLink*>(pComponent);
            if (!pLink->m_isDirty && !pLink->m_isPropertiesDirty) {
                continue;
            }

            const SR_MATH_NS::FVector3 start = pLink->GetWorldStart();
            const SR_MATH_NS::FVector3 end = pLink->GetWorldEnd();
            const bool isChanged = pLink->m_isPropertiesDirty || !pLink->m_hasAppliedBounds ||
                !isSamePoint(start, pLink->m_appliedStart) || !isSamePoint(end, pLink->m_appliedEnd);

            if (isChanged) {
                pLink->m_appliedStart = start;
                pLink->m_appliedEnd = end;
                MarkSourceBounds(pLink->GetWorldBounds(), pLink->m_appliedBounds, pLink->m_hasAppliedBounds);
            }

            pLink->m_isDirty = false;
            pLink->m_isPropertiesDirty = false;
        }
    }

    void NavigationSystem::MarkSourceBounds(const SR_MATH_NS::AABB& bounds, SR_MATH_NS::AABB& appliedBounds, bool& hasAppliedBounds) {
        if (hasAppliedBounds) {
            MarkWorldDirty(appliedBounds);
        }

        MarkWorldDirty(bounds);
        appliedBounds = bounds;
        hasAppliedBounds = true;
    }

    bool NavigationSystem::GetLocalVolume(const RegionState& state, const NavModifierVolume& volume, SR_NAVIGATION_NS::NavConvexVolume& result) {
        const int32_t area = FindAreaType(state.region, volume.m_areaType);
        if (area < 0) {
            return false;
        }

        std::array<SR_MATH_NS::FVector3, 8> corners;
        volume.GetWorldCorners(corners);
        for (auto&& corner : corners) {
            corner = state.region.ToLocal(corner);
        }

        result = SR_NAVIGATION_NS::NavConvexVolume::FromPoints(corners, static_cast<uint8_t>(area));
        return result.points.size() >= 3 && result.maxY > result.minY;
    }

    void NavigationSystem::ApplyClosedVolumes(RegionState& state, uint32_t agentType, int32_t tileX, int32_t tileZ) {
        for (auto&& pComponent : GetScene()->GetActiveComponents<NavModifierVolume>()) {
            auto&& pVolume = static_cast<NavModifierVolume*>(pComponent);
            SR_NAVIGATION_NS::NavConvexVolume volume;
            if (!pVolume->m_isPassable && GetLocalVolume(state, *pVolume, volume)) {
                state.region.SetVolumePassable(agentType, volume, false, tileX, tileZ);
            }
        }
    }

    int32_t NavigationSystem::FindAreaType(const SR_NAVIGATION_NS::NavigationRegion& region, SR_UTILS_NS::StringAtom name) {
        const int32_t area = region.FindAreaType(name);
        if (area >= 0) {
            return area;
        }

        for (auto&& unknown : m_unknownAreas) {
            if (unknown == name) {
                return SR_ID_INVALID;
            }
        }

        SR_WARN("NavigationSystem::FindAreaType() : area type '{}' is not in the navigation settings '{}'", name.c_str(), m_settingsPath.ToStringRef());
        m_unknownAreas.push_back(name);

        return SR_ID_INVALID;
    }

    void NavigationSystem::MarkDirty(RegionState& state, const SR_MATH_NS::AABB& localBounds) {
        auto&& region = state.region;

        for (uint32_t agentType = 0; agentType < region.GetAgentTypeCount(); ++agentType) {
            auto&& agent = region.GetAgentType(agentType);
            auto&& pLayer = region.GetLayer(agentType);
            if (!pLayer) {
                continue;
            }

            /// Тайл видит геометрию за своим краем на радиус агента и рамку Recast
            const float_t border = agent.radius + agent.cellSize * 4.f;

            int32_t minX = 0;
            int32_t minZ = 0;
            int32_t maxX = 0;
            int32_t maxZ = 0;
            pLayer->GetTileCoord(localBounds.min - SR_MATH_NS::FVector3(border), minX, minZ);
            pLayer->GetTileCoord(localBounds.max + SR_MATH_NS::FVector3(border), maxX, maxZ);

            auto&& tiles = state.tiles[agentType];
            for (int32_t tileX = minX; tileX <= maxX; ++tileX) {
                for (int32_t tileZ = minZ; tileZ <= maxZ; ++tileZ) {
                    if (tiles.contains(GetTileKey(tileX, tileZ))) {
                        region.MarkTileDirty(agentType, tileX, tileZ);
                    }
                }
            }
        }
    }

    void NavigationSystem::MarkAllDirty(RegionState& state) {
        for (uint32_t agentType = 0; agentType < state.tiles.size(); ++agentType) {
            for (auto&& [key, tile] : state.tiles[agentType]) {
                state.region.MarkTileDirty(agentType, tile.tileX, tile.tileZ);
            }
        }
    }

    void NavigationSystem::ApplyResults() {
        SR_TRACY_ZONE;

        m_results.clear();
        m_worker.TakeResults(m_results, m_maxTileAddsPerFrame);

        for (auto&& result : m_results) {
            RegionState* pState = nullptr;
            if (m_pActive && m_pActive->generation == result.generation) {
                pState = m_pActive;
            }
            else if (m_pPending && m_pPending->generation == result.generation) {
                pState = m_pPending;
            }

            if (!pState || result.agentType >= pState->tiles.size()) {
                continue;
            }

            auto&& tiles = pState->tiles[result.agentType];
            auto&& pIt = tiles.find(GetTileKey(result.tileX, result.tileZ));
            if (pIt == tiles.end()) {
                continue;
            }

            auto&& tile = pIt->second;
            tile.isInFlight = false;

            m_lastBuildTimeMs = result.buildTimeMs;
            m_maxBuildTimeMs = SR_MAX(m_maxBuildTimeMs, result.buildTimeMs);

            bool isApplied = false;
            if (result.isSuccess) {
                /// false и у тайла, помеченного грязным во время сборки: это не отказ сетки
                isApplied = pState->region.ApplyTile(result.agentType, result.tileX, result.tileZ, result.revision, std::move(result.data)) ||
                    pState->region.GetTileRevision(result.agentType, result.tileX, result.tileZ) != result.revision;

                if (!isApplied) {
                    tile.isBuilt = false;
                    tile.isDebugDirty = true;
                }
            }

            if (!isApplied) {
                ++tile.failures;
                tile.retryTime = m_time + SR_MIN(0.5 * std::pow(2.0, static_cast<double_t>(tile.failures - 1)), 30.0);
                continue;
            }

            tile.failures = 0;
            ApplyClosedVolumes(*pState, result.agentType, result.tileX, result.tileZ);
            tile.isBuilt = true;
            tile.isDebugDirty = true;
        }

        m_results.clear();
    }

    void NavigationSystem::UpdateTiles(RegionState& state) {
        SR_TRACY_ZONE;

        auto&& region = state.region;

        /// С террейном поверхность есть только в зоне LOD0 вокруг его наблюдателя.
        /// Слоты тайлов достаются наблюдателям по порядку, камера - первая
        m_observers.clear();
        m_observers.push_back(ObserverInfo { state.observer, m_radius });
        if (!m_hasTerrain && IsPlayingMode()) {
            for (auto&& pComponent : GetScene()->GetActiveComponents<NavAgent>()) {
                auto&& pAgent = static_cast<NavAgent*>(pComponent);
                auto&& pTransform = pAgent->GetTransform();
                if (pTransform && pAgent->IsStepSimulated()) {
                    m_observers.push_back(ObserverInfo { region.ToLocal(pTransform->GetGlobalTranslation()), m_agentRadius });
                }
            }
        }

        for (uint32_t agentType = 0; agentType < state.tiles.size(); ++agentType) {
            auto&& tiles = state.tiles[agentType];
            auto&& pLayer = region.GetLayer(agentType);
            if (!pLayer) {
                continue;
            }

            const float_t tileSize = pLayer->GetTileSize();
            const SR_MATH_NS::FVector3 origin = pLayer->GetTileOrigin();

            auto&& getDistance = [tileSize, &origin](const SR_MATH_NS::FVector3& observer, int32_t tileX, int32_t tileZ) {
                const float_t tileMinX = origin.x + static_cast<float_t>(tileX) * tileSize;
                const float_t tileMinZ = origin.z + static_cast<float_t>(tileZ) * tileSize;
                const float_t dx = observer.x - SR_CLAMP(observer.x, tileMinX, tileMinX + tileSize);
                const float_t dz = observer.z - SR_CLAMP(observer.z, tileMinZ, tileMinZ + tileSize);
                return SR_SQRT(dx * dx + dz * dz);
            };

            for (auto&& [key, tile] : tiles) {
                tile.isWanted = false;
            }

            /// Ненужный тайл в сборке не выгрузить: слоты для таких тайлов остаются в запасе
            const uint32_t maxWantedTiles = state.maxTiles - SR_MIN(m_maxBuildsInFlight, state.maxTiles / 2);
            uint32_t wantedCount = 0;
            bool isOverflow = false;

            for (auto&& observer : m_observers) {
                int32_t minX = 0;
                int32_t minZ = 0;
                int32_t maxX = 0;
                int32_t maxZ = 0;
                pLayer->GetTileCoord(observer.position - SR_MATH_NS::FVector3(observer.radius), minX, minZ);
                pLayer->GetTileCoord(observer.position + SR_MATH_NS::FVector3(observer.radius), maxX, maxZ);

                for (int32_t tileX = minX; tileX <= maxX; ++tileX) {
                    for (int32_t tileZ = minZ; tileZ <= maxZ; ++tileZ) {
                        const float_t distance = getDistance(observer.position, tileX, tileZ);
                        if (distance > observer.radius) {
                            continue;
                        }

                        const uint64_t key = GetTileKey(tileX, tileZ);
                        auto&& pIt = tiles.find(key);
                        if (pIt == tiles.end() || !pIt->second.isWanted) {
                            if (wantedCount >= maxWantedTiles) {
                                isOverflow = true;
                                continue;
                            }
                            ++wantedCount;
                        }

                        if (pIt == tiles.end()) {
                            TileInfo info;
                            info.tileX = tileX;
                            info.tileZ = tileZ;
                            tiles[key] = info;
                            region.MarkTileDirty(agentType, tileX, tileZ);
                        }

                        auto&& tile = tiles[key];
                        tile.distance = tile.isWanted ? SR_MIN(tile.distance, distance) : distance;
                        tile.isWanted = true;
                    }
                }
            }

            if (isOverflow && !state.isOverflowWarned) {
                state.isOverflowWarned = true;
                SR_WARN("NavigationSystem::UpdateTiles() : zones of {} observers need more than {} tiles, the last ones have no mesh: decrease radius or agentRadius",
                    m_observers.size(), maxWantedTiles
                );
            }

            /// Тайл в сборке не выгружается: его результат применился бы к уже удалённому тайлу
            m_scratchKeys.clear();
            for (auto&& [key, tile] : tiles) {
                if (tile.isWanted || tile.isInFlight) {
                    continue;
                }

                bool isNear = false;
                for (auto&& observer : m_observers) {
                    if (getDistance(observer.position, tile.tileX, tile.tileZ) <= observer.radius + m_unloadMargin) {
                        isNear = true;
                        break;
                    }
                }

                if (!isNear) {
                    m_scratchKeys.push_back(key);
                }
            }

            /// Нужным тайлам не хватает слотов: тайлы запаса выгрузки освобождают их раньше
            if (tiles.size() - m_scratchKeys.size() > state.maxTiles) {
                m_scratchKeys.clear();
                for (auto&& [key, tile] : tiles) {
                    if (!tile.isWanted && !tile.isInFlight) {
                        m_scratchKeys.push_back(key);
                    }
                }
            }

            for (auto&& key : m_scratchKeys) {
                auto&& tile = tiles[key];
                RemoveTileDebug(tile);
                region.RemoveTile(agentType, tile.tileX, tile.tileZ);
                tiles.erase(key);
            }
        }
    }

    void NavigationSystem::ScheduleBuilds() {
        SR_TRACY_ZONE;

        const auto startTime = std::chrono::steady_clock::now();
        bool isFirst = true;

        while (m_worker.GetPendingCount() < m_maxBuildsInFlight) {
            if (!isFirst && std::chrono::duration<float_t, std::milli>(std::chrono::steady_clock::now() - startTime).count() >= m_snapshotBudgetMs) {
                break;
            }

            /// Новый регион строится первым: пока он не готов, запросы идут в старый с сильнее наклонёнными тайлами.
            /// Каждая вторая сборка - перестройка уже собранного тайла старого региона
            uint32_t agentType = 0;
            RegionState* pState = nullptr;
            TileInfo* pTile = nullptr;

            m_isActiveTurn = !m_isActiveTurn;
            if (m_pPending && m_isActiveTurn) {
                uint32_t activeType = 0;
                TileInfo* pActiveTile = FindBuildCandidate(*m_pActive, activeType);
                if (pActiveTile && pActiveTile->isBuilt) {
                    pState = m_pActive;
                    pTile = pActiveTile;
                    agentType = activeType;
                }
            }

            if (!pTile && m_pPending) {
                pState = m_pPending;
                pTile = FindBuildCandidate(*pState, agentType);
            }

            if (!pTile) {
                pState = m_pActive;
                pTile = FindBuildCandidate(*pState, agentType);
            }

            if (!pTile) {
                break;
            }

            isFirst = false;
            pTile->lastAttemptFrame = m_frame;

            /// Террейн в тайле ещё грузится: попытка не считается сборкой и повторится в следующем кадре
            NavigationBuildJob job;
            pTile->isWaitingTerrain = !CollectTileInput(*pState, agentType, pTile->tileX, pTile->tileZ, job.input);
            if (pTile->isWaitingTerrain) {
                continue;
            }

            pTile->lastBuildTime = m_time;

            auto&& region = pState->region;
            job.agentType = agentType;
            job.tileX = pTile->tileX;
            job.tileZ = pTile->tileZ;
            job.revision = region.GetTileRevision(agentType, pTile->tileX, pTile->tileZ);
            job.generation = pState->generation;
            job.config = region.GetBuildConfig(agentType, pTile->tileX, pTile->tileZ);

            pTile->isInFlight = true;
            m_worker.Push(std::move(job));
        }
    }

    NavigationSystem::TileInfo* NavigationSystem::FindBuildCandidate(RegionState& state, uint32_t& agentType) {
        TileInfo* pBest = nullptr;

        for (uint32_t type = 0; type < state.tiles.size(); ++type) {
            for (auto&& [key, tile] : state.tiles[type]) {
                if (!tile.isWanted || tile.isInFlight || tile.lastAttemptFrame == m_frame || (pBest && tile.distance >= pBest->distance)) {
                    continue;
                }

                if (tile.lastBuildTime >= 0.0 && m_time - tile.lastBuildTime < static_cast<double_t>(m_minRebuildInterval)) {
                    continue;
                }

                if (tile.failures > 0 && m_time < tile.retryTime) {
                    continue;
                }

                if (!state.region.IsTileDirty(type, tile.tileX, tile.tileZ)) {
                    continue;
                }

                agentType = type;
                pBest = &tile;
            }
        }

        return pBest;
    }

    bool NavigationSystem::CollectTileInput(RegionState& state, uint32_t agentType, int32_t tileX, int32_t tileZ, SR_NAVIGATION_NS::NavTileInput& input) {
        SR_TRACY_ZONE;

        auto&& region = state.region;
        const SR_MATH_NS::AABB bounds = GetTileBounds(state, agentType, tileX, tileZ);

        if (auto&& pTerrain = GetTerrain()) {
            auto&& pGenerator = pTerrain->GetChunkGenerator();
            auto&& pDataGenerator = pTerrain->GetChunkDataGenerator();
            if (pGenerator && pDataGenerator) {
                const SR_MATH_NS::AABB terrainBounds = TransformBounds(bounds, SR_MATH_NS::FVector3::Zero(), region.GetAnchorRotation(), state.anchorTerrain);
                if (!pGenerator->IsSurfaceReady(terrainBounds)) {
                    return false;
                }

                m_scratchVertices.clear();
                m_scratchIndices.clear();
                pGenerator->ForEachSurfaceChunk(terrainBounds, [this, pDataGenerator](const ITerrainChunk& chunk) {
                    pDataGenerator->CollectSurfaceTriangles(chunk, m_scratchVertices, m_scratchIndices);
                });

                for (auto&& vertex : m_scratchVertices) {
                    vertex = state.inverseRotation * (vertex - state.anchorTerrain);
                }

                input.AddTriangles(
                    std::span<const SR_MATH_NS::FVector3>(m_scratchVertices.data(), m_scratchVertices.size()),
                    std::span<const int32_t>(m_scratchIndices.data(), m_scratchIndices.size())
                );
            }
        }

        for (auto&& pComponent : GetScene()->GetActiveComponents<SR_PTYPES_NS::CollisionShape>()) {
            auto&& pShape = static_cast<SR_PTYPES_NS::CollisionShape*>(pComponent);
            if (!pShape->IsStaticCollision()) {
                continue;
            }

            pShape->ForEachWorldBox([&](const SR_MATH_NS::FVector3& center, const SR_MATH_NS::FVector3& halfExtents, const SR_MATH_NS::Quaternion& rotation) {
                const SR_MATH_NS::FVector3 localCenter = region.ToLocal(center);
                const float_t radius = halfExtents.Length();
                if (localCenter.x + radius < bounds.min.x || localCenter.x - radius > bounds.max.x ||
                    localCenter.y + radius < bounds.min.y || localCenter.y - radius > bounds.max.y ||
                    localCenter.z + radius < bounds.min.z || localCenter.z - radius > bounds.max.z)
                {
                    return;
                }

                input.AddBox(localCenter, halfExtents, state.inverseRotation * rotation);
            });
        }

        for (auto&& pComponent : GetScene()->GetActiveComponents<NavModifierVolume>()) {
            SR_NAVIGATION_NS::NavConvexVolume volume;
            if (!GetLocalVolume(state, *static_cast<NavModifierVolume*>(pComponent), volume)) {
                continue;
            }

            SR_MATH_NS::FVector3 min = volume.points[0];
            SR_MATH_NS::FVector3 max = volume.points[0];
            for (auto&& point : volume.points) {
                min = min.Min(point);
                max = max.Max(point);
            }

            if (max.x < bounds.min.x || min.x > bounds.max.x || max.z < bounds.min.z || min.z > bounds.max.z ||
                volume.maxY < bounds.min.y || volume.minY > bounds.max.y)
            {
                continue;
            }

            input.AddVolume(std::move(volume));
        }

        for (auto&& pComponent : GetScene()->GetActiveComponents<NavLink>()) {
            auto&& pLink = static_cast<NavLink*>(pComponent);
            const int32_t area = pLink->m_areaType.empty() ? static_cast<int32_t>(region.GetDefaultArea()) : FindAreaType(region, pLink->m_areaType);
            if (area < 0) {
                continue;
            }

            SR_NAVIGATION_NS::NavLinkInput link;
            link.start = region.ToLocal(pLink->GetWorldStart());
            link.end = region.ToLocal(pLink->GetWorldEnd());
            link.radius = pLink->m_radius;
            link.area = static_cast<uint8_t>(area);
            link.isBidirectional = pLink->m_isBidirectional;

            /// Detour сам отбросит связи, начало которых вне тайла
            if (link.start.x < bounds.min.x || link.start.x > bounds.max.x || link.start.z < bounds.min.z || link.start.z > bounds.max.z) {
                continue;
            }

            /// Detour соединяет конец связи только в тайле начала и восьми соседних
            int32_t startX = 0;
            int32_t startZ = 0;
            int32_t endX = 0;
            int32_t endZ = 0;
            region.GetTileCoord(agentType, link.start, startX, startZ);
            region.GetTileCoord(agentType, link.end, endX, endZ);
            if ((SR_ABS(endX - startX) > 1 || SR_ABS(endZ - startZ) > 1) && !pLink->m_isTooLongWarned) {
                SR_WARN("NavigationSystem::CollectTileInput() : link '{}' ends farther than the next tile of agent type '{}', it is not connected",
                    pLink->GetGameObject() ? pLink->GetGameObject()->GetName().c_str() : "", region.GetAgentType(agentType).name.c_str()
                );
                pLink->m_isTooLongWarned = true;
            }

            input.AddLink(link);
        }

        return true;
    }

    void NavigationSystem::UpdateAgents(float_t dt) {
        SR_TRACY_ZONE;

        m_agentsCount = 0;

        auto&& pScene = GetScene();
        if (!m_pActive || !IsPlayingMode() || IsPausedMode() || dt <= 0.f) {
            return;
        }

        if (!m_isAvoidanceReady) {
            m_isAvoidanceReady = m_avoidance.Init();
        }

        auto&& region = m_pActive->region;
        region.UpdatePathQueues(m_pathIterationsPerFrame);

        m_scratchAgents.clear();
        for (auto&& pComponent : pScene->GetActiveComponents<NavAgent>()) {
            auto&& pAgent = static_cast<NavAgent*>(pComponent);
            if (pAgent->StepSimulation(region, m_pActive->generation)) {
                m_scratchAgents.push_back(pAgent);
            }
        }
        m_agentsCount = static_cast<uint32_t>(m_scratchAgents.size());

        for (auto&& pAgent : m_scratchAgents) {
            pAgent->StepPath(*this, region, m_pActive->generation, dt);
        }

        /// Обработчик события агента мог выключить его или другого агента
        for (SR_UTILS_NS::SizeType i = 0; i < m_scratchAgents.size();) {
            if (m_scratchAgents[i]->IsActive()) {
                ++i;
            }
            else {
                m_scratchAgents.erase(m_scratchAgents.begin() + static_cast<int64_t>(i));
            }
        }

        m_neighbors.clear();
        for (auto&& pAgent : m_scratchAgents) {
            m_neighbors.push_back(pAgent->GetNeighborInfo());
        }

        /// CharacterController без агента этого процесса - препятствия, которые агенты всегда обходят
        m_scratchControllerPositions.clear();
        for (auto&& pComponent : pScene->GetActiveComponents<SR_PHYSICS_NS::CharacterController>()) {
            auto&& pController = static_cast<SR_PHYSICS_NS::CharacterController*>(pComponent);
            auto&& pGameObject = pController->GetGameObject();
            auto&& pTransform = pController->GetTransform();
            if (!pGameObject || !pTransform) {
                continue;
            }

            auto&& pAgent = pGameObject->GetComponent<NavAgent>();
            if (pAgent && pAgent->IsActive() && pAgent->IsStepSimulated()) {
                continue;
            }

            const SR_MATH_NS::FVector3 position = pTransform->GetGlobalTranslation();
            const SR_MATH_NS::FVector3 up = GetUpDirection(position);
            auto&& config = pController->GetConfig();

            SR_MATH_NS::FVector3 velocity;
            auto&& pIt = m_controllerPositions.find(pController);
            if (pIt != m_controllerPositions.end()) {
                velocity = m_pActive->inverseRotation * ((position - pIt->second) / dt);
                velocity.y = 0.f;
            }
            m_scratchControllerPositions[pController] = position;

            auto&& neighbor = m_neighbors.emplace_back();
            neighbor.position = region.ToLocal(position + config.offset - up * (config.height * 0.5f + config.radius));
            neighbor.velocity = velocity;
            neighbor.desiredVelocity = velocity;
            neighbor.radius = config.radius;
            neighbor.priority = 1.f;
            neighbor.pOwner = pController;
        }
        std::swap(m_controllerPositions, m_scratchControllerPositions);

        for (auto&& pAgent : m_scratchAgents) {
            pAgent->StepVelocity(m_avoidance, m_neighbors, dt);
        }

        for (auto&& pAgent : m_scratchAgents) {
            pAgent->StepMovement(*this, region, dt);
        }
    }

    void NavigationSystem::UpdateDebug() {
        SR_TRACY_ZONE;

        if (!m_pActive) {
            return;
        }

        auto&& state = *m_pActive;
        auto&& region = state.region;

        /// Линии в мировых координатах: сдвиг якоря требует перерисовать все
        const bool isAnchorMoved = (state.debugAnchor - region.GetAnchorPosition()).Length() > 1e-3f;
        state.debugAnchor = region.GetAnchorPosition();

        for (uint32_t agentType = 0; agentType < state.tiles.size(); ++agentType) {
            const bool isDrawn = m_debugDraw && agentType == m_debugAgentType;

            for (auto&& [key, tile] : state.tiles[agentType]) {
                if (!isDrawn) {
                    RemoveTileDebug(tile);
                    continue;
                }

                if (tile.isDebugDirty || isAnchorMoved || (tile.isBuilt && tile.debugLines.empty())) {
                    DrawTileDebug(agentType, tile);
                }
            }
        }
    }

    void NavigationSystem::DrawTileDebug(uint32_t agentType, TileInfo& tile) {
        RemoveTileDebug(tile);
        tile.isDebugDirty = false;

        auto&& region = m_pActive->region;
        const SR_MATH_NS::FVector3 lift = region.ToWorldDirection(SR_MATH_NS::FVector3(0.f, 0.05f, 0.f));
        const SR_MATH_NS::FColor borderColor(1.f, 0.2f, 0.2f, 1.f);
        const SR_MATH_NS::FColor innerColor(0.2f, 1.f, 0.3f, 0.6f);

        auto&& pLayer = region.GetLayer(agentType);
        if (!pLayer) {
            return;
        }

        pLayer->ForEachTileEdge(tile.tileX, tile.tileZ, [&](const SR_MATH_NS::FVector3& a, const SR_MATH_NS::FVector3& b, bool isBorder) {
            const uint64_t id = SR_UTILS_NS::DebugDraw::Instance().DrawLine(region.ToWorld(a) + lift, region.ToWorld(b) + lift,
                isBorder ? borderColor : innerColor, SR_FLOAT_MAX
            );
            tile.debugLines.push_back(id);
        });
    }

    void NavigationSystem::RemoveTileDebug(TileInfo& tile) {
        for (auto&& id : tile.debugLines) {
            SR_UTILS_NS::DebugDraw::Instance().Remove(id);
        }
        tile.debugLines.clear();
    }

    void NavigationSystem::UpdateStatistics() {
        m_tilesCount = 0;
        m_dirtyTilesCount = 0;

        for (uint32_t agentType = 0; m_pActive && agentType < m_pActive->tiles.size(); ++agentType) {
            m_tilesCount += GetTileCount(agentType);
            m_dirtyTilesCount += GetDirtyTileCount(agentType);
        }

        m_pendingBuildsCount = m_worker.GetPendingCount();
    }

    SR_MATH_NS::AABB NavigationSystem::GetTileBounds(const RegionState& state, uint32_t agentType, int32_t tileX, int32_t tileZ) const {
        auto&& agent = state.region.GetAgentType(agentType);
        auto&& pLayer = state.region.GetLayer(agentType);
        if (!pLayer) {
            return SR_MATH_NS::AABB();
        }

        const float_t tileSize = pLayer->GetTileSize();
        const SR_MATH_NS::FVector3 origin = pLayer->GetTileOrigin();
        const float_t border = agent.radius + agent.cellSize * 4.f;
        const float_t minX = origin.x + static_cast<float_t>(tileX) * tileSize - border;
        const float_t minZ = origin.z + static_cast<float_t>(tileZ) * tileSize - border;
        const float_t size = tileSize + border * 2.f;

        return SR_MATH_NS::AABB(
            SR_MATH_NS::FVector3(minX, state.bandCenter - m_verticalRange, minZ),
            SR_MATH_NS::FVector3(minX + size, state.bandCenter + m_verticalRange, minZ + size)
        );
    }

    SR_MATH_NS::AABB NavigationSystem::TransformBounds(const SR_MATH_NS::AABB& bounds, const SR_MATH_NS::FVector3& origin,
        const SR_MATH_NS::Quaternion& rotation, const SR_MATH_NS::FVector3& translation)
    {
        SR_MATH_NS::AABB result;

        for (int32_t i = 0; i < 8; ++i) {
            const SR_MATH_NS::FVector3 corner(
                (i & 1) ? bounds.max.x : bounds.min.x,
                (i & 2) ? bounds.max.y : bounds.min.y,
                (i & 4) ? bounds.max.z : bounds.min.z
            );

            const SR_MATH_NS::FVector3 transformed = rotation * (corner - origin) + translation;
            if (i == 0) {
                result = SR_MATH_NS::AABB(transformed, transformed);
            }
            else {
                result.min = result.min.Min(transformed);
                result.max = result.max.Max(transformed);
            }
        }

        return result;
    }

    int32_t NavigationSystem::FindAgentType(SR_UTILS_NS::StringAtom name) const {
        return m_pActive ? m_pActive->region.FindAgentType(name) : SR_ID_INVALID;
    }

    bool NavigationSystem::FindPath(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to,
        const SR_NAVIGATION_NS::NavQueryFilter& filter, SR_NAVIGATION_NS::NavPath& path) const
    {
        if (!m_pActive) {
            path.Clear();
            return false;
        }

        return m_pActive->region.FindPath(agentType, from, to, filter, path);
    }

    bool NavigationSystem::FindNearestPoint(uint32_t agentType, const SR_MATH_NS::FVector3& point, const SR_NAVIGATION_NS::NavQueryFilter& filter,
        SR_MATH_NS::FVector3& result) const
    {
        return m_pActive && m_pActive->region.FindNearestPoint(agentType, point, filter, result);
    }

    bool NavigationSystem::Raycast(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to,
        const SR_NAVIGATION_NS::NavQueryFilter& filter, SR_NAVIGATION_NS::NavRaycastHit& hit) const
    {
        return m_pActive && m_pActive->region.Raycast(agentType, from, to, filter, hit);
    }

    bool NavigationSystem::FindRandomPoint(uint32_t agentType, const SR_MATH_NS::FVector3& center, float_t radius,
        const SR_NAVIGATION_NS::NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const
    {
        return m_pActive && m_pActive->region.FindRandomPoint(agentType, center, radius, filter, result);
    }

    float_t NavigationSystem::GetPathLength(int32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to) const {
        SR_NAVIGATION_NS::NavPath path;
        if (agentType < 0 || !FindPath(static_cast<uint32_t>(agentType), from, to, SR_NAVIGATION_NS::NavQueryFilter(), path)) {
            return -1.f;
        }

        float_t length = 0.f;
        for (SR_UTILS_NS::SizeType i = 1; i < path.points.size(); ++i) {
            length += (path.points[i].position - path.points[i - 1].position).Length();
        }
        return length;
    }

    bool NavigationSystem::IsPathComplete(int32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to) const {
        SR_NAVIGATION_NS::NavPath path;
        return agentType >= 0 && FindPath(static_cast<uint32_t>(agentType), from, to, SR_NAVIGATION_NS::NavQueryFilter(), path) &&
            path.status == SR_NAVIGATION_NS::NavPathStatus::Complete;
    }

    SR_MATH_NS::FVector3 NavigationSystem::GetUpDirection(const SR_MATH_NS::FVector3& position) const {
        if (auto&& pTerrain = GetTerrain()) {
            return pTerrain->GetUpDirection(position);
        }

        const SR_MATH_NS::FVector3 axisY(0.f, 1.f, 0.f);
        return m_pActive ? m_pActive->region.ToWorldDirection(axisY) : axisY;
    }

    bool NavigationSystem::IsTileReadyAt(uint32_t agentType, const SR_MATH_NS::FVector3& position) const {
        if (!m_pActive || agentType >= m_pActive->tiles.size()) {
            return false;
        }

        auto&& region = m_pActive->region;

        int32_t tileX = 0;
        int32_t tileZ = 0;
        region.GetTileCoord(agentType, position, tileX, tileZ);

        auto&& tiles = m_pActive->tiles[agentType];
        auto&& pIt = tiles.find(GetTileKey(tileX, tileZ));
        return pIt != tiles.end() && pIt->second.isBuilt && !region.IsTileDirty(agentType, tileX, tileZ);
    }

    uint32_t NavigationSystem::GetTileCount(uint32_t agentType) const {
        return m_pActive && agentType < m_pActive->tiles.size() ? static_cast<uint32_t>(m_pActive->tiles[agentType].size()) : 0;
    }

    uint32_t NavigationSystem::GetDirtyTileCount(uint32_t agentType) const {
        if (!m_pActive || agentType >= m_pActive->tiles.size()) {
            return 0;
        }

        uint32_t count = 0;
        for (auto&& [key, tile] : m_pActive->tiles[agentType]) {
            if (m_pActive->region.IsTileDirty(agentType, tile.tileX, tile.tileZ)) {
                ++count;
            }
        }
        return count;
    }

    uint64_t NavigationSystem::GetTileKey(int32_t tileX, int32_t tileZ) noexcept {
        return (static_cast<uint64_t>(static_cast<uint32_t>(tileX)) << 32) | static_cast<uint64_t>(static_cast<uint32_t>(tileZ));
    }

    void NavigationSystem::Register() {
        auto&& pScene = TryGetScene();
        if (m_pRegisteredScene || !pScene) {
            return;
        }

        pScene->RegisterActiveComponent(this);
        m_pRegisteredScene = pScene;
    }

    void NavigationSystem::Unregister() {
        if (!m_pRegisteredScene) {
            return;
        }

        m_pRegisteredScene->UnregisterActiveComponent(this);
        m_pRegisteredScene = nullptr;
    }
}

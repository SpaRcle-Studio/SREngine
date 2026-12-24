//
// Created by Monika on 24.12.2026.
//

#include <Engine/Navigation/NavigationSystem.h>
#include <Engine/World/Terrain.h>

#include <Graphics/Render/RenderScene.h>
#include <Graphics/Types/Camera.h>

#include <Physics/CollisionShape.h>
#include <Physics/PhysicsScene.h>

#include <Utils/DebugDraw.h>
#include <Utils/ECS/GameObject.h>
#include <Utils/Resources/ResourceManager.h>
#include <Utils/World/Scene.h>

#include <Codegen/NavigationSystem.generated.hpp>

namespace SR_CORE_NS {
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

        /// С террейном якорь - начало его координат, его берёт UpdateAnchor
        if (!m_hasTerrain && m_region.IsValid()) {
            m_region.SetAnchorPosition(m_region.GetAnchorPosition() - delta);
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

        if (!m_region.IsValid() && !Init()) {
            return;
        }

        m_time += static_cast<double_t>(dt);
        ++m_frame;

        UpdateAnchor();
        m_observer = GetObserverLocal();
        UpdateBand(m_observer);

        CollectChanges();
        ApplyResults();
        UpdateTiles(m_observer);
        ScheduleBuilds();
        UpdateDebug();
        UpdateStatistics();
    }

    bool NavigationSystem::IsWorking() const {
        auto&& pScene = TryGetScene();
        if (!pScene || !IsActive()) {
            return false;
        }

        return !pScene->IsEditorMode() || m_editorPreview;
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

        if (pTerrain && pTerrain->GetShape() == TerrainShape::Sphere) {
            SR_WARN("NavigationSystem::Init() : spherical terrain is not supported yet, the navigation mesh is built with a fixed up axis!");
        }

        const SR_MATH_NS::FVector3 anchor = pTerrain ? pTerrain->GetTerrainOrigin() : SR_MATH_NS::FVector3::Zero();
        if (!m_region.Init(m_pSettings->agentTypes, m_pSettings->areaTypes, anchor, SR_MATH_NS::Quaternion::Identity())) {
            SR_ERROR("NavigationSystem::Init() : failed to create a navigation region!");
            return false;
        }

        ++m_generation;
        m_tiles.clear();
        m_tiles.resize(m_region.GetAgentTypeCount());
        m_isBandValid = false;
        m_lastBuildTimeMs = 0.f;
        m_maxBuildTimeMs = 0.f;

        if (pTerrain && pTerrain->GetChunkGenerator()) {
            m_terrainRevision = pTerrain->GetChunkGenerator()->GetSurfaceRevision();
        }

        if (auto&& pPhysicsScene = dynamic_cast<SR_PHYSICS_NS::PhysicsScene*>(GetScene()->GetModule("Physics"))) {
            m_staticRevision = pPhysicsScene->GetStaticRevision();
        }

        SR_LOG("NavigationSystem::Init() : navigation is initialized, agent types: {}, terrain: {}", m_region.GetAgentTypeCount(), m_hasTerrain);

        return true;
    }

    void NavigationSystem::Shutdown() {
        if (!m_region.IsValid() && !m_pSettings) {
            return;
        }

        m_worker.Stop();
        m_results.clear();

        for (auto&& tiles : m_tiles) {
            for (auto&& [key, tile] : tiles) {
                RemoveTileDebug(tile);
            }
        }

        m_tiles.clear();
        m_region.Clear();
        ++m_generation;

        if (m_pSettings) {
            m_pSettings->RemoveUsePoint();
            m_pSettings = nullptr;
        }
    }

    Terrain* NavigationSystem::GetTerrain() const {
        auto&& pGameObject = GetGameObject();
        if (!pGameObject) {
            return nullptr;
        }
        return pGameObject->GetComponent<Terrain>().Get();
    }

    SR_MATH_NS::FVector3 NavigationSystem::GetObserverLocal() const {
        if (auto&& pTerrain = GetTerrain()) {
            return pTerrain->GetObserver().position;
        }

        auto&& pScene = GetScene();

        SR_GTYPES_NS::Camera::Ptr pCamera;
        if (auto&& pRenderScene = dynamic_cast<SR_GRAPH_NS::RenderScene*>(pScene->GetModule("Render"))) {
            pCamera = pScene->IsEditorMode() ? pRenderScene->GetMainCamera() : pRenderScene->GetGameCamera();
            if (!pCamera) {
                pCamera = pRenderScene->GetMainCamera();
            }
        }

        return pCamera ? m_region.ToLocal(pCamera->GetPosition()) : m_observer;
    }

    void NavigationSystem::UpdateAnchor() {
        if (m_hasTerrain) {
            if (auto&& pTerrain = GetTerrain()) {
                m_region.SetAnchorPosition(pTerrain->GetTerrainOrigin());
            }
        }
    }

    void NavigationSystem::UpdateBand(const SR_MATH_NS::FVector3& observer) {
        /// Высота области тайла привязана к шагу, а не к наблюдателю
        const float_t step = SR_MAX(m_verticalRange * 0.5f, 1.f);
        const float_t bandCenter = std::floor(observer.y / step) * step + step * 0.5f;

        if (m_isBandValid && SR_EQUALS(bandCenter, m_bandCenter)) {
            return;
        }

        m_bandCenter = bandCenter;

        if (m_isBandValid) {
            MarkAllDirty();
        }

        m_isBandValid = true;
    }

    void NavigationSystem::CollectChanges() {
        SR_TRACY_ZONE;

        if (auto&& pTerrain = GetTerrain()) {
            if (auto&& pGenerator = pTerrain->GetChunkGenerator()) {
                /// Координаты террейна - локальные координаты региона: якорь в начале террейна без поворота
                const bool isComplete = pGenerator->ForEachSurfaceChangeSince(m_terrainRevision, [this](const SR_MATH_NS::AABB& bounds) {
                    MarkDirty(bounds);
                });

                if (!isComplete) {
                    MarkAllDirty();
                }

                m_terrainRevision = pGenerator->GetSurfaceRevision();
            }
        }

        if (auto&& pPhysicsScene = dynamic_cast<SR_PHYSICS_NS::PhysicsScene*>(GetScene()->GetModule("Physics"))) {
            const bool isComplete = pPhysicsScene->ForEachStaticChangeSince(m_staticRevision, [this](const SR_MATH_NS::AABB& bounds) {
                MarkDirty(ToLocalBounds(bounds));
            });

            if (!isComplete) {
                MarkAllDirty();
            }

            m_staticRevision = pPhysicsScene->GetStaticRevision();
        }
    }

    void NavigationSystem::MarkDirty(const SR_MATH_NS::AABB& localBounds) {
        for (uint32_t agentType = 0; agentType < m_region.GetAgentTypeCount(); ++agentType) {
            auto&& agent = m_region.GetAgentType(agentType);

            /// Тайл видит геометрию за своим краем на радиус агента и рамку Recast
            const float_t border = agent.radius + agent.cellSize * 4.f;

            int32_t minX = 0;
            int32_t minZ = 0;
            int32_t maxX = 0;
            int32_t maxZ = 0;
            auto&& navMesh = m_region.GetNavMesh(agentType);
            navMesh.GetTileCoord(localBounds.min - SR_MATH_NS::FVector3(border), minX, minZ);
            navMesh.GetTileCoord(localBounds.max + SR_MATH_NS::FVector3(border), maxX, maxZ);

            auto&& tiles = m_tiles[agentType];
            for (int32_t tileX = minX; tileX <= maxX; ++tileX) {
                for (int32_t tileZ = minZ; tileZ <= maxZ; ++tileZ) {
                    if (tiles.contains(GetTileKey(tileX, tileZ))) {
                        m_region.MarkTileDirty(agentType, tileX, tileZ);
                    }
                }
            }
        }
    }

    void NavigationSystem::MarkAllDirty() {
        for (uint32_t agentType = 0; agentType < m_tiles.size(); ++agentType) {
            for (auto&& [key, tile] : m_tiles[agentType]) {
                m_region.MarkTileDirty(agentType, tile.tileX, tile.tileZ);
            }
        }
    }

    void NavigationSystem::ApplyResults() {
        SR_TRACY_ZONE;

        m_results.clear();
        m_worker.TakeResults(m_results, m_maxTileAddsPerFrame);

        for (auto&& result : m_results) {
            if (result.generation != m_generation || result.agentType >= m_tiles.size()) {
                continue;
            }

            auto&& tiles = m_tiles[result.agentType];
            auto&& pIt = tiles.find(GetTileKey(result.tileX, result.tileZ));
            if (pIt == tiles.end()) {
                continue;
            }

            auto&& tile = pIt->second;
            tile.isInFlight = false;

            m_lastBuildTimeMs = result.buildTimeMs;
            m_maxBuildTimeMs = SR_MAX(m_maxBuildTimeMs, result.buildTimeMs);

            if (!result.isSuccess) {
                continue;
            }

            m_region.ApplyTile(result.agentType, result.tileX, result.tileZ, result.revision, std::move(result.data));
            tile.isBuilt = true;
            tile.isDebugDirty = true;
        }

        m_results.clear();
    }

    void NavigationSystem::UpdateTiles(const SR_MATH_NS::FVector3& observer) {
        SR_TRACY_ZONE;

        for (uint32_t agentType = 0; agentType < m_tiles.size(); ++agentType) {
            auto&& tiles = m_tiles[agentType];
            auto&& navMesh = m_region.GetNavMesh(agentType);
            const float_t tileSize = navMesh.GetParams().tileSize;
            const SR_MATH_NS::FVector3 origin = navMesh.GetParams().origin;

            for (auto&& [key, tile] : tiles) {
                tile.isWanted = false;
            }

            int32_t minX = 0;
            int32_t minZ = 0;
            int32_t maxX = 0;
            int32_t maxZ = 0;
            navMesh.GetTileCoord(observer - SR_MATH_NS::FVector3(m_radius), minX, minZ);
            navMesh.GetTileCoord(observer + SR_MATH_NS::FVector3(m_radius), maxX, maxZ);

            for (int32_t tileX = minX; tileX <= maxX; ++tileX) {
                for (int32_t tileZ = minZ; tileZ <= maxZ; ++tileZ) {
                    const float_t tileMinX = origin.x + static_cast<float_t>(tileX) * tileSize;
                    const float_t tileMinZ = origin.z + static_cast<float_t>(tileZ) * tileSize;
                    const float_t dx = observer.x - SR_CLAMP(observer.x, tileMinX, tileMinX + tileSize);
                    const float_t dz = observer.z - SR_CLAMP(observer.z, tileMinZ, tileMinZ + tileSize);
                    const float_t distance = SR_SQRT(dx * dx + dz * dz);
                    if (distance > m_radius) {
                        continue;
                    }

                    const uint64_t key = GetTileKey(tileX, tileZ);
                    if (!tiles.contains(key)) {
                        TileInfo info;
                        info.tileX = tileX;
                        info.tileZ = tileZ;
                        tiles[key] = info;
                        m_region.MarkTileDirty(agentType, tileX, tileZ);
                    }

                    auto&& tile = tiles[key];
                    tile.isWanted = true;
                    tile.distance = distance;
                }
            }

            /// Тайл в сборке не выгружается: его результат применился бы к уже удалённому тайлу
            m_scratchKeys.clear();
            for (auto&& [key, tile] : tiles) {
                if (tile.isWanted || tile.isInFlight) {
                    continue;
                }

                const float_t tileMinX = origin.x + static_cast<float_t>(tile.tileX) * tileSize;
                const float_t tileMinZ = origin.z + static_cast<float_t>(tile.tileZ) * tileSize;
                const float_t dx = observer.x - SR_CLAMP(observer.x, tileMinX, tileMinX + tileSize);
                const float_t dz = observer.z - SR_CLAMP(observer.z, tileMinZ, tileMinZ + tileSize);
                if (SR_SQRT(dx * dx + dz * dz) > m_radius + m_unloadMargin) {
                    m_scratchKeys.push_back(key);
                }
            }

            for (auto&& key : m_scratchKeys) {
                auto&& tile = tiles[key];
                RemoveTileDebug(tile);
                m_region.RemoveTile(agentType, tile.tileX, tile.tileZ);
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

            uint32_t bestAgentType = 0;
            TileInfo* pBest = nullptr;
            for (uint32_t agentType = 0; agentType < m_tiles.size(); ++agentType) {
                for (auto&& [key, tile] : m_tiles[agentType]) {
                    if (!tile.isWanted || tile.isInFlight || tile.lastAttemptFrame == m_frame || (pBest && tile.distance >= pBest->distance)) {
                        continue;
                    }

                    if (tile.lastBuildTime >= 0.0 && m_time - tile.lastBuildTime < static_cast<double_t>(m_minRebuildInterval)) {
                        continue;
                    }

                    if (!m_region.IsTileDirty(agentType, tile.tileX, tile.tileZ)) {
                        continue;
                    }

                    bestAgentType = agentType;
                    pBest = &tile;
                }
            }

            if (!pBest) {
                break;
            }

            isFirst = false;
            pBest->lastAttemptFrame = m_frame;

            /// Террейн в тайле ещё грузится: попытка не считается сборкой и повторится в следующем кадре
            NavigationBuildJob job;
            if (!CollectTileInput(bestAgentType, pBest->tileX, pBest->tileZ, job.input)) {
                continue;
            }

            pBest->lastBuildTime = m_time;

            job.agentType = bestAgentType;
            job.tileX = pBest->tileX;
            job.tileZ = pBest->tileZ;
            job.revision = m_region.GetTileRevision(bestAgentType, pBest->tileX, pBest->tileZ);
            job.generation = m_generation;
            job.config = m_region.GetBuildConfig(bestAgentType, pBest->tileX, pBest->tileZ);

            pBest->isInFlight = true;
            m_worker.Push(std::move(job));
        }
    }

    bool NavigationSystem::CollectTileInput(uint32_t agentType, int32_t tileX, int32_t tileZ, SR_NAVIGATION_NS::NavTileInput& input) {
        SR_TRACY_ZONE;

        const SR_MATH_NS::AABB bounds = GetTileBounds(agentType, tileX, tileZ);

        if (auto&& pTerrain = GetTerrain()) {
            auto&& pGenerator = pTerrain->GetChunkGenerator();
            auto&& pDataGenerator = pTerrain->GetChunkDataGenerator();
            if (pGenerator && pDataGenerator) {
                if (!pGenerator->IsSurfaceReady(bounds)) {
                    return false;
                }

                m_scratchVertices.clear();
                m_scratchIndices.clear();
                pGenerator->ForEachSurfaceChunk(bounds, [this, pDataGenerator](const ITerrainChunk& chunk) {
                    pDataGenerator->CollectSurfaceTriangles(chunk, m_scratchVertices, m_scratchIndices);
                });

                input.AddTriangles(
                    std::span<const SR_MATH_NS::FVector3>(m_scratchVertices.data(), m_scratchVertices.size()),
                    std::span<const int32_t>(m_scratchIndices.data(), m_scratchIndices.size())
                );
            }
        }

        const SR_MATH_NS::Quaternion inverseRotation = m_region.GetAnchorRotation().Inverse();

        for (auto&& pComponent : GetScene()->GetActiveComponents<SR_PTYPES_NS::CollisionShape>()) {
            auto&& pShape = static_cast<SR_PTYPES_NS::CollisionShape*>(pComponent);
            if (!pShape->IsStaticCollision()) {
                continue;
            }

            pShape->ForEachWorldBox([&](const SR_MATH_NS::FVector3& center, const SR_MATH_NS::FVector3& halfExtents, const SR_MATH_NS::Quaternion& rotation) {
                const SR_MATH_NS::FVector3 localCenter = m_region.ToLocal(center);
                const float_t radius = halfExtents.Length();
                if (localCenter.x + radius < bounds.min.x || localCenter.x - radius > bounds.max.x ||
                    localCenter.y + radius < bounds.min.y || localCenter.y - radius > bounds.max.y ||
                    localCenter.z + radius < bounds.min.z || localCenter.z - radius > bounds.max.z)
                {
                    return;
                }

                input.AddBox(localCenter, halfExtents, inverseRotation * rotation);
            });
        }

        return true;
    }

    void NavigationSystem::UpdateDebug() {
        SR_TRACY_ZONE;

        /// Линии в мировых координатах: сдвиг якоря требует перерисовать все
        const bool isAnchorMoved = (m_debugAnchor - m_region.GetAnchorPosition()).Length() > 1e-3f;
        m_debugAnchor = m_region.GetAnchorPosition();

        for (uint32_t agentType = 0; agentType < m_tiles.size(); ++agentType) {
            const bool isDrawn = m_debugDraw && agentType == m_debugAgentType;

            for (auto&& [key, tile] : m_tiles[agentType]) {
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

        const SR_MATH_NS::FVector3 lift = m_region.ToWorldDirection(SR_MATH_NS::FVector3(0.f, 0.05f, 0.f));
        const SR_MATH_NS::FColor borderColor(1.f, 0.2f, 0.2f, 1.f);
        const SR_MATH_NS::FColor innerColor(0.2f, 1.f, 0.3f, 0.6f);

        m_region.GetNavMesh(agentType).ForEachTileEdge(tile.tileX, tile.tileZ, [&](const SR_MATH_NS::FVector3& a, const SR_MATH_NS::FVector3& b, bool isBorder) {
            const uint64_t id = SR_UTILS_NS::DebugDraw::Instance().DrawLine(m_region.ToWorld(a) + lift, m_region.ToWorld(b) + lift,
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

        for (uint32_t agentType = 0; agentType < m_tiles.size(); ++agentType) {
            m_tilesCount += GetTileCount(agentType);
            m_dirtyTilesCount += GetDirtyTileCount(agentType);
        }

        m_pendingBuildsCount = m_worker.GetPendingCount();
    }

    SR_MATH_NS::AABB NavigationSystem::GetTileBounds(uint32_t agentType, int32_t tileX, int32_t tileZ) const {
        auto&& agent = m_region.GetAgentType(agentType);
        auto&& params = m_region.GetNavMesh(agentType).GetParams();

        const float_t border = agent.radius + agent.cellSize * 4.f;
        const float_t minX = params.origin.x + static_cast<float_t>(tileX) * params.tileSize - border;
        const float_t minZ = params.origin.z + static_cast<float_t>(tileZ) * params.tileSize - border;
        const float_t size = params.tileSize + border * 2.f;

        return SR_MATH_NS::AABB(
            SR_MATH_NS::FVector3(minX, m_bandCenter - m_verticalRange, minZ),
            SR_MATH_NS::FVector3(minX + size, m_bandCenter + m_verticalRange, minZ + size)
        );
    }

    SR_MATH_NS::AABB NavigationSystem::ToLocalBounds(const SR_MATH_NS::AABB& worldBounds) const {
        SR_MATH_NS::AABB result;

        for (int32_t i = 0; i < 8; ++i) {
            const SR_MATH_NS::FVector3 corner(
                (i & 1) ? worldBounds.max.x : worldBounds.min.x,
                (i & 2) ? worldBounds.max.y : worldBounds.min.y,
                (i & 4) ? worldBounds.max.z : worldBounds.min.z
            );

            const SR_MATH_NS::FVector3 local = m_region.ToLocal(corner);
            if (i == 0) {
                result = SR_MATH_NS::AABB(local, local);
            }
            else {
                result.min = result.min.Min(local);
                result.max = result.max.Max(local);
            }
        }

        return result;
    }

    int32_t NavigationSystem::FindAgentType(SR_UTILS_NS::StringAtom name) const {
        return m_region.FindAgentType(name);
    }

    bool NavigationSystem::FindPath(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to,
        const SR_NAVIGATION_NS::NavQueryFilter& filter, SR_NAVIGATION_NS::NavPath& path) const
    {
        return m_region.FindPath(agentType, from, to, filter, path);
    }

    bool NavigationSystem::FindNearestPoint(uint32_t agentType, const SR_MATH_NS::FVector3& point, const SR_NAVIGATION_NS::NavQueryFilter& filter,
        SR_MATH_NS::FVector3& result) const
    {
        return m_region.FindNearestPoint(agentType, point, filter, result);
    }

    bool NavigationSystem::Raycast(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to,
        const SR_NAVIGATION_NS::NavQueryFilter& filter, SR_NAVIGATION_NS::NavRaycastHit& hit) const
    {
        return m_region.Raycast(agentType, from, to, filter, hit);
    }

    bool NavigationSystem::FindRandomPoint(uint32_t agentType, const SR_MATH_NS::FVector3& center, float_t radius,
        const SR_NAVIGATION_NS::NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const
    {
        return m_region.FindRandomPoint(agentType, center, radius, filter, result);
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

    bool NavigationSystem::IsTileReadyAt(uint32_t agentType, const SR_MATH_NS::FVector3& position) const {
        if (agentType >= m_tiles.size()) {
            return false;
        }

        int32_t tileX = 0;
        int32_t tileZ = 0;
        m_region.GetTileCoord(agentType, position, tileX, tileZ);

        auto&& tiles = m_tiles[agentType];
        auto&& pIt = tiles.find(GetTileKey(tileX, tileZ));
        return pIt != tiles.end() && pIt->second.isBuilt && !m_region.IsTileDirty(agentType, tileX, tileZ);
    }

    uint32_t NavigationSystem::GetTileCount(uint32_t agentType) const {
        return agentType < m_tiles.size() ? static_cast<uint32_t>(m_tiles[agentType].size()) : 0;
    }

    uint32_t NavigationSystem::GetDirtyTileCount(uint32_t agentType) const {
        if (agentType >= m_tiles.size()) {
            return 0;
        }

        uint32_t count = 0;
        for (auto&& [key, tile] : m_tiles[agentType]) {
            if (m_region.IsTileDirty(agentType, tile.tileX, tile.tileZ)) {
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

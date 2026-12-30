//
// Created by Monika on 24.12.2026.
//

#include <Navigation/RecastNavLayer.h>
#include <Navigation/NavTileBuilder.h>

namespace SR_NAVIGATION_NS {
    SR_UTILS_NS::StringAtom RecastNavLayer::GetName() {
        static const SR_UTILS_NS::StringAtom name = "Recast";
        return name;
    }

    const NavMeshQuery& RecastNavLayer::GetQuery(const INavLayer& layer) {
        SRAssert(layer.GetBackendName() == GetName());
        return static_cast<const RecastNavLayer&>(layer).m_query;
    }

    bool RecastNavLayer::Init(const NavAgentTypeInfo& agentType, uint32_t maxTiles, const std::array<float_t, SR_NAV_MAX_AREA_TYPES>& areaCosts) {
        uint32_t tileBits = 0;
        while ((1u << tileBits) < maxTiles) {
            ++tileBits;
        }

        /// Ссылка на полигон Detour - 32 бита: 10 на соль, остальные делят тайлы и полигоны тайла
        if (tileBits > 20) {
            SR_ERROR("RecastNavLayer::Init() : too many tiles: {}!", maxTiles);
            return false;
        }

        NavMeshParams params;
        params.tileSize = NavTileBuilder::GetTileWorldSize(agentType);
        params.maxTiles = maxTiles;
        params.maxPolysPerTile = 1u << (22 - tileBits);

        if (!m_navMesh.Init(params) || !m_query.Init(m_navMesh) || !m_pathQueue.Init(m_navMesh)) {
            SR_ERROR("RecastNavLayer::Init() : failed to create navigation mesh for agent type '{}'!", agentType.name);
            return false;
        }

        const float_t horizontalExtent = agentType.radius * 2.f + agentType.cellSize * 2.f;
        const SR_MATH_NS::FVector3 searchExtents(horizontalExtent, agentType.height, horizontalExtent);
        m_query.SetAreaCosts(areaCosts);
        m_query.SetSearchExtents(searchExtents);
        m_pathQueue.SetAreaCosts(areaCosts);
        m_pathQueue.SetSearchExtents(searchExtents);

        return true;
    }

    bool RecastNavLayer::SetTile(NavTileData&& data) {
        return m_navMesh.SetTile(std::move(data));
    }

    void RecastNavLayer::RemoveTile(int32_t tileX, int32_t tileZ) {
        m_navMesh.RemoveTile(tileX, tileZ);
    }

    bool RecastNavLayer::HasTile(int32_t tileX, int32_t tileZ) const {
        return m_navMesh.HasTile(tileX, tileZ);
    }

    uint32_t RecastNavLayer::GetTileCount() const {
        return m_navMesh.GetTileCount();
    }

    void RecastNavLayer::ForEachTileEdge(int32_t tileX, int32_t tileZ,
        const SR_HTYPES_NS::Function<void(const SR_MATH_NS::FVector3&, const SR_MATH_NS::FVector3&, bool isBorder)>& callback) const
    {
        m_navMesh.ForEachTileEdge(tileX, tileZ, callback);
    }

    uint32_t RecastNavLayer::SetVolumePassable(const NavConvexVolume& volume, bool isPassable) {
        return m_navMesh.SetVolumePassable(volume, isPassable);
    }

    uint32_t RecastNavLayer::SetVolumePassable(const NavConvexVolume& volume, bool isPassable, int32_t tileX, int32_t tileZ) {
        return m_navMesh.SetVolumePassable(volume, isPassable, tileX, tileZ);
    }

    bool RecastNavLayer::FindPath(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavPath& path) const {
        return m_query.FindPath(from, to, filter, path);
    }

    bool RecastNavLayer::FindNearestPoint(const SR_MATH_NS::FVector3& point, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const {
        return m_query.FindNearestPoint(point, filter, result);
    }

    bool RecastNavLayer::Raycast(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavRaycastHit& hit) const {
        return m_query.Raycast(from, to, filter, hit);
    }

    bool RecastNavLayer::FindRandomPoint(const SR_MATH_NS::FVector3& center, float_t radius, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const {
        return m_query.FindRandomPoint(center, radius, filter, result);
    }

    uint32_t RecastNavLayer::RequestPath(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter) {
        return m_pathQueue.Request(from, to, filter);
    }

    uint32_t RecastNavLayer::UpdatePaths(uint32_t maxIterations) {
        return m_pathQueue.Update(maxIterations);
    }

    void RecastNavLayer::CancelPath(uint32_t id) {
        m_pathQueue.Cancel(id);
    }

    NavPathRequestStatus RecastNavLayer::GetPathStatus(uint32_t id) const {
        return m_pathQueue.GetStatus(id);
    }

    bool RecastNavLayer::GetPathResult(uint32_t id, NavPathResultInfo& info) const {
        return m_pathQueue.GetResult(id, info);
    }

    bool RecastNavLayer::ApplyPathResult(uint32_t id, INavFollower& follower) {
        if (follower.GetBackendName() != GetName()) {
            SR_ERROR("RecastNavLayer::ApplyPathResult() : follower of backend '{}' is used with a Recast layer!", follower.GetBackendName().c_str());
            m_pathQueue.Cancel(id);
            return false;
        }

        return m_pathQueue.ApplyResult(id, static_cast<NavCorridor&>(follower));
    }

    uint32_t RecastNavLayer::GetPendingPathCount() const {
        return m_pathQueue.GetPendingCount();
    }

    INavFollower* RecastNavLayer::CreateFollower() const {
        auto&& pCorridor = new NavCorridor();
        if (!pCorridor->Init()) {
            delete pCorridor;
            return nullptr;
        }
        return pCorridor;
    }
}

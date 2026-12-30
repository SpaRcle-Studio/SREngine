//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_RECAST_NAV_LAYER_H
#define SR_ENGINE_NAVIGATION_RECAST_NAV_LAYER_H

#include <Navigation/NavCorridor.h>
#include <Navigation/NavLayer.h>
#include <Navigation/NavMesh.h>
#include <Navigation/NavMeshQuery.h>
#include <Navigation/NavPathQueue.h>
#include <Navigation/NavigationSettings.h>

namespace SR_NAVIGATION_NS {
    /// Слой ходьбы по поверхности: сетка тайлов Detour, тайлы собирает NavTileBuilder, ведущий - NavCorridor
    class SR_NAVIGATION_DLL_API RecastNavLayer final : public INavLayer {
    public:
        SR_NODISCARD static SR_UTILS_NS::StringAtom GetName();
        /// Запросы слоя этого бэкенда; слой другого бэкенда - ошибка вызывающего
        SR_NODISCARD static const NavMeshQuery& GetQuery(const INavLayer& layer);

        bool Init(const NavAgentTypeInfo& agentType, uint32_t maxTiles, const std::array<float_t, SR_NAV_MAX_AREA_TYPES>& areaCosts);

        SR_NODISCARD const NavMesh& GetNavMesh() const noexcept { return m_navMesh; }
        SR_NODISCARD const NavMeshQuery& GetQuery() const noexcept { return m_query; }

    public:
        SR_NODISCARD SR_UTILS_NS::StringAtom GetBackendName() const override { return GetName(); }

        SR_NODISCARD float_t GetTileSize() const override { return m_navMesh.GetParams().tileSize; }
        SR_NODISCARD SR_MATH_NS::FVector3 GetTileOrigin() const override { return m_navMesh.GetParams().origin; }
        SR_NODISCARD uint32_t GetMaxPolysPerTile() const override { return m_navMesh.GetParams().maxPolysPerTile; }

        bool SetTile(NavTileData&& data) override;
        void RemoveTile(int32_t tileX, int32_t tileZ) override;
        SR_NODISCARD bool HasTile(int32_t tileX, int32_t tileZ) const override;
        SR_NODISCARD uint32_t GetTileCount() const override;
        void ForEachTileEdge(int32_t tileX, int32_t tileZ,
            const SR_HTYPES_NS::Function<void(const SR_MATH_NS::FVector3&, const SR_MATH_NS::FVector3&, bool isBorder)>& callback) const override;
        uint32_t SetVolumePassable(const NavConvexVolume& volume, bool isPassable) override;
        uint32_t SetVolumePassable(const NavConvexVolume& volume, bool isPassable, int32_t tileX, int32_t tileZ) override;

        bool FindPath(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavPath& path) const override;
        SR_NODISCARD bool FindNearestPoint(const SR_MATH_NS::FVector3& point, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const override;
        SR_NODISCARD bool Raycast(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavRaycastHit& hit) const override;
        SR_NODISCARD bool FindRandomPoint(const SR_MATH_NS::FVector3& center, float_t radius, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const override;

        SR_NODISCARD uint32_t RequestPath(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter) override;
        uint32_t UpdatePaths(uint32_t maxIterations) override;
        void CancelPath(uint32_t id) override;
        SR_NODISCARD NavPathRequestStatus GetPathStatus(uint32_t id) const override;
        SR_NODISCARD bool GetPathResult(uint32_t id, NavPathResultInfo& info) const override;
        bool ApplyPathResult(uint32_t id, INavFollower& follower) override;
        SR_NODISCARD uint32_t GetPendingPathCount() const override;

        SR_NODISCARD INavFollower* CreateFollower() const override;

    private:
        NavMesh m_navMesh;
        NavMeshQuery m_query;
        NavPathQueue m_pathQueue;

    };
}

#endif //SR_ENGINE_NAVIGATION_RECAST_NAV_LAYER_H

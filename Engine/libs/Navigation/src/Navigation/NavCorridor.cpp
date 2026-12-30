//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavCorridor.h>
#include <Navigation/RecastNavLayer.h>
#include <Navigation/Recast/NavCorridorImpl.h>

#ifdef SR_NAVIGATION_USE_RECAST
    #include <DetourCommon.h>
#endif

namespace SR_NAVIGATION_NS {
    NavCorridor::NavCorridor() = default;

    NavCorridor::~NavCorridor() {
        Clear();
    }

    bool NavCorridor::Init(uint32_t maxPolys) {
        Clear();

    #ifdef SR_NAVIGATION_USE_RECAST
        m_pImpl = new Impl();
        if (!m_pImpl->corridor.init(static_cast<int32_t>(maxPolys))) {
            SR_ERROR("NavCorridor::Init() : failed to initialize a corridor for {} polygons!", maxPolys);
            Clear();
            return false;
        }
        return true;
    #else
        return false;
    #endif
    }

    void NavCorridor::Clear() {
        delete m_pImpl;
        m_pImpl = nullptr;
    }

    SR_UTILS_NS::StringAtom NavCorridor::GetBackendName() const {
        return RecastNavLayer::GetName();
    }

    bool NavCorridor::Reset(const INavLayer& layer, const SR_MATH_NS::FVector3& position, const SR_MATH_NS::FVector3& extents, const NavQueryFilter& filter) {
        return Reset(RecastNavLayer::GetQuery(layer), position, extents, filter);
    }

    bool NavCorridor::MovePosition(const INavLayer& layer, const SR_MATH_NS::FVector3& position, const NavQueryFilter& filter) {
        return MovePosition(RecastNavLayer::GetQuery(layer), position, filter);
    }

    bool NavCorridor::IsValid(const INavLayer& layer, const NavQueryFilter& filter) const {
        return IsValid(RecastNavLayer::GetQuery(layer), filter);
    }

    uint32_t NavCorridor::FindCorners(const INavLayer& layer, const NavQueryFilter& filter, std::span<NavCorner> corners) const {
        return FindCorners(RecastNavLayer::GetQuery(layer), filter, corners);
    }

    bool NavCorridor::MoveOverLink(const INavLayer& layer, const NavCorner& corner, SR_MATH_NS::FVector3& start, SR_MATH_NS::FVector3& end) {
        return MoveOverLink(RecastNavLayer::GetQuery(layer), corner, start, end);
    }

    void NavCorridor::OptimizeVisibility(const INavLayer& layer, const NavQueryFilter& filter, const SR_MATH_NS::FVector3& next, float_t range) {
        OptimizeVisibility(RecastNavLayer::GetQuery(layer), filter, next, range);
    }

    void NavCorridor::UpdateBoundary(const INavLayer& layer, const NavQueryFilter& filter, float_t range) {
        UpdateBoundary(RecastNavLayer::GetQuery(layer), filter, range);
    }

    bool NavCorridor::Reset(const NavMeshQuery& query, const SR_MATH_NS::FVector3& position, const SR_MATH_NS::FVector3& extents, const NavQueryFilter& filter) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || !query.m_pImpl) {
            return false;
        }

        dtQueryFilter queryFilter;
        NavMeshQuery::Impl::FillFilter(filter, query.GetAreaCosts(), queryFilter);

        dtPolyRef polyRef = 0;
        SR_MATH_NS::FVector3 nearest = position;
        query.m_pImpl->pQuery->findNearestPoly(position.coord, extents.coord, &queryFilter, &polyRef, nearest.coord);

        m_pImpl->hasPath = false;
        m_pImpl->boundary.reset();
        m_pImpl->corridor.reset(polyRef, polyRef != 0 ? nearest.coord : position.coord);
        return polyRef != 0;
    #else
        return false;
    #endif
    }

    void NavCorridor::ClearPath() {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return;
        }

        const SR_MATH_NS::FVector3 position = GetPosition();
        m_pImpl->corridor.reset(m_pImpl->corridor.getFirstPoly(), position.coord);
        m_pImpl->hasPath = false;
    #endif
    }

    bool NavCorridor::MovePosition(const NavMeshQuery& query, const SR_MATH_NS::FVector3& position, const NavQueryFilter& filter) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || !query.m_pImpl || !IsOnMesh()) {
            return false;
        }

        dtQueryFilter queryFilter;
        NavMeshQuery::Impl::FillFilter(filter, query.GetAreaCosts(), queryFilter);

        return m_pImpl->corridor.movePosition(position.coord, query.m_pImpl->pQuery, &queryFilter);
    #else
        return false;
    #endif
    }

    bool NavCorridor::IsValid(const NavMeshQuery& query, const NavQueryFilter& filter, uint32_t lookAhead) const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || !query.m_pImpl || !IsOnMesh()) {
            return false;
        }

        dtQueryFilter queryFilter;
        NavMeshQuery::Impl::FillFilter(filter, query.GetAreaCosts(), queryFilter);

        return m_pImpl->corridor.isValid(static_cast<int32_t>(lookAhead), query.m_pImpl->pQuery, &queryFilter);
    #else
        return false;
    #endif
    }

    uint32_t NavCorridor::FindCorners(const NavMeshQuery& query, const NavQueryFilter& filter, std::span<NavCorner> corners) const {
    #ifdef SR_NAVIGATION_USE_RECAST
        static constexpr int32_t SR_NAV_MAX_CORNERS = 8;

        if (!m_pImpl || !query.m_pImpl || !IsOnMesh() || corners.empty()) {
            return 0;
        }

        dtQueryFilter queryFilter;
        NavMeshQuery::Impl::FillFilter(filter, query.GetAreaCosts(), queryFilter);

        std::array<float_t, SR_NAV_MAX_CORNERS * 3> points;
        std::array<uint8_t, SR_NAV_MAX_CORNERS> flags;
        std::array<dtPolyRef, SR_NAV_MAX_CORNERS> polys;

        const int32_t maxCorners = SR_MIN(static_cast<int32_t>(corners.size()), SR_NAV_MAX_CORNERS);
        const int32_t count = m_pImpl->corridor.findCorners(points.data(), flags.data(), polys.data(), maxCorners,
            query.m_pImpl->pQuery, &queryFilter
        );

        auto&& navMesh = *query.m_pImpl->pNavMesh;
        for (int32_t i = 0; i < count; ++i) {
            auto&& corner = corners[i];
            corner.position = SR_MATH_NS::FVector3(points[i * 3], points[i * 3 + 1], points[i * 3 + 2]);
            corner.isEnd = (flags[i] & DT_STRAIGHTPATH_END) != 0;
            corner.isLink = (flags[i] & DT_STRAIGHTPATH_OFFMESH_CONNECTION) != 0;
            corner.handle = polys[i];
            /// Полигон угла - тот, в который ведёт угол; отрезок к углу лежит в предыдущем
            corner.area = NavMeshQuery::Impl::GetPolyAreaType(navMesh, i == 0 ? m_pImpl->corridor.getFirstPoly() : polys[i - 1]);
        }

        return static_cast<uint32_t>(count);
    #else
        return 0;
    #endif
    }

    bool NavCorridor::MoveOverLink(const NavMeshQuery& query, const NavCorner& corner, SR_MATH_NS::FVector3& start, SR_MATH_NS::FVector3& end) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || !query.m_pImpl || !IsOnMesh() || !corner.isLink || corner.handle == 0) {
            return false;
        }

        std::array<dtPolyRef, 2> refs = { };
        std::array<float_t, 3> startPosition = { };
        std::array<float_t, 3> endPosition = { };
        if (!m_pImpl->corridor.moveOverOffmeshConnection(static_cast<dtPolyRef>(corner.handle), refs.data(), startPosition.data(),
            endPosition.data(), query.m_pImpl->pQuery))
        {
            return false;
        }

        start = SR_MATH_NS::FVector3(startPosition[0], startPosition[1], startPosition[2]);
        end = SR_MATH_NS::FVector3(endPosition[0], endPosition[1], endPosition[2]);
        m_pImpl->boundary.reset();

        return true;
    #else
        return false;
    #endif
    }

    void NavCorridor::OptimizeVisibility(const NavMeshQuery& query, const NavQueryFilter& filter, const SR_MATH_NS::FVector3& next, float_t range) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || !query.m_pImpl || !IsOnMesh()) {
            return;
        }

        static constexpr int32_t SR_NAV_MAX_RAY_POLYS = 64;

        dtQueryFilter queryFilter;
        NavMeshQuery::Impl::FillFilter(filter, query.GetAreaCosts(), queryFilter);

        auto&& corridor = m_pImpl->corridor;
        auto&& navMesh = *query.m_pImpl->pNavMesh;
        const float_t* pPosition = corridor.getPos();

        /// Тот же луч, что у optimizePathVisibility: он ограничен range
        std::array<float_t, 3> goal = { next.x, next.y, next.z };
        const float_t distance = dtVdist2D(pPosition, goal.data());
        if (distance < 0.01f) {
            return;
        }
        if (distance > range) {
            std::array<float_t, 3> delta;
            dtVsub(delta.data(), goal.data(), pPosition);
            dtVmad(goal.data(), pPosition, delta.data(), range / distance);
        }

        /// Луч Detour не знает стоимости областей: срезанный путь не должен заходить в области дороже тех, по которым
        /// идёт коридор, иначе агент срезает угол через обходимую дорогую область
        std::array<dtPolyRef, SR_NAV_MAX_RAY_POLYS> rayPolys;
        dtRaycastHit hit;
        hit.path = rayPolys.data();
        hit.maxPath = SR_NAV_MAX_RAY_POLYS;
        if (dtStatusFailed(query.m_pImpl->pQuery->raycast(corridor.getFirstPoly(), pPosition, goal.data(), &queryFilter, 0, &hit))) {
            return;
        }

        /// Луч заменяет коридор до последнего общего с ним полигона (dtMergeCorridorStartShortcut)
        int32_t replacedCount = corridor.getPathCount();
        for (int32_t i = corridor.getPathCount() - 1; i >= 0; --i) {
            bool isCommon = false;
            for (int32_t j = 0; j < hit.pathCount && !isCommon; ++j) {
                isCommon = rayPolys[j] == corridor.getPath()[i];
            }

            if (isCommon) {
                replacedCount = i + 1;
                break;
            }
        }

        float_t maxCorridorCost = 0.f;
        for (int32_t i = 0; i < replacedCount; ++i) {
            uint8_t area = 0;
            if (dtStatusSucceed(navMesh.getPolyArea(corridor.getPath()[i], &area))) {
                maxCorridorCost = SR_MAX(maxCorridorCost, queryFilter.getAreaCost(area));
            }
        }

        for (int32_t i = 0; i < hit.pathCount; ++i) {
            uint8_t area = 0;
            if (dtStatusSucceed(navMesh.getPolyArea(rayPolys[i], &area)) && queryFilter.getAreaCost(area) > maxCorridorCost + 1e-3f) {
                return;
            }
        }

        corridor.optimizePathVisibility(next.coord, range, query.m_pImpl->pQuery, &queryFilter);
    #endif
    }

    void NavCorridor::UpdateBoundary(const NavMeshQuery& query, const NavQueryFilter& filter, float_t range) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || !query.m_pImpl || !IsOnMesh()) {
            return;
        }

        dtQueryFilter queryFilter;
        NavMeshQuery::Impl::FillFilter(filter, query.GetAreaCosts(), queryFilter);

        auto&& boundary = m_pImpl->boundary;
        const float_t* pPosition = m_pImpl->corridor.getPos();
        const float_t* pCenter = boundary.getCenter();

        const float_t dx = pPosition[0] - pCenter[0];
        const float_t dz = pPosition[2] - pCenter[2];
        const float_t updateDistance = range * 0.25f;

        if (dx * dx + dz * dz > updateDistance * updateDistance || !boundary.isValid(query.m_pImpl->pQuery, &queryFilter)) {
            boundary.update(m_pImpl->corridor.getFirstPoly(), pPosition, range, query.m_pImpl->pQuery, &queryFilter);
        }
    #endif
    }

    uint32_t NavCorridor::GetBoundarySegmentCount() const {
    #ifdef SR_NAVIGATION_USE_RECAST
        return m_pImpl ? static_cast<uint32_t>(m_pImpl->boundary.getSegmentCount()) : 0;
    #else
        return 0;
    #endif
    }

    void NavCorridor::GetBoundarySegment(uint32_t index, SR_MATH_NS::FVector3& start, SR_MATH_NS::FVector3& end) const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || index >= GetBoundarySegmentCount()) {
            return;
        }

        const float_t* pSegment = m_pImpl->boundary.getSegment(static_cast<int32_t>(index));
        start = SR_MATH_NS::FVector3(pSegment[0], pSegment[1], pSegment[2]);
        end = SR_MATH_NS::FVector3(pSegment[3], pSegment[4], pSegment[5]);
    #endif
    }

    bool NavCorridor::IsOnMesh() const {
    #ifdef SR_NAVIGATION_USE_RECAST
        return m_pImpl && m_pImpl->corridor.getFirstPoly() != 0;
    #else
        return false;
    #endif
    }

    bool NavCorridor::HasPath() const {
        return m_pImpl && m_pImpl->hasPath && IsOnMesh();
    }

    SR_MATH_NS::FVector3 NavCorridor::GetPosition() const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pImpl) {
            const float_t* pPosition = m_pImpl->corridor.getPos();
            return SR_MATH_NS::FVector3(pPosition[0], pPosition[1], pPosition[2]);
        }
    #endif
        return SR_MATH_NS::FVector3::Zero();
    }

    SR_MATH_NS::FVector3 NavCorridor::GetTarget() const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pImpl) {
            const float_t* pTarget = m_pImpl->corridor.getTarget();
            return SR_MATH_NS::FVector3(pTarget[0], pTarget[1], pTarget[2]);
        }
    #endif
        return SR_MATH_NS::FVector3::Zero();
    }

    uint8_t NavCorridor::GetArea(const NavMeshQuery& query) const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!IsOnMesh() || !query.m_pImpl) {
            return SR_NAV_NO_AREA;
        }
        return NavMeshQuery::Impl::GetPolyAreaType(*query.m_pImpl->pNavMesh, m_pImpl->corridor.getFirstPoly());
    #else
        return SR_NAV_NO_AREA;
    #endif
    }
}

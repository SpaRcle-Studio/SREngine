//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavMeshQuery.h>
#include <Navigation/Recast/NavMeshImpl.h>

#include <Utils/Common/Numeric.h>

#ifdef SR_NAVIGATION_USE_RECAST
    #include <DetourCommon.h>
    #include <DetourNavMeshQuery.h>
#endif

namespace SR_NAVIGATION_NS {
    static constexpr int32_t SR_NAV_MAX_PATH_POLYS = 512;
    static constexpr int32_t SR_NAV_MAX_PATH_POINTS = 256;

    struct NavMeshQuery::Impl {
    #ifdef SR_NAVIGATION_USE_RECAST
        dtNavMeshQuery* pQuery = nullptr;
        const dtNavMesh* pNavMesh = nullptr;

        void FillFilter(const NavQueryFilter& filter, const std::array<float_t, SR_NAV_MAX_AREA_TYPES>& areaCosts, dtQueryFilter& result) const {
            result.setIncludeFlags(filter.areaMask);
            result.setExcludeFlags(0);
            for (uint8_t area = 0; area < SR_NAV_MAX_AREA_TYPES; ++area) {
                result.setAreaCost(area + 1, areaCosts[area] * filter.areaCosts[area]);
            }
        }

        SR_NODISCARD uint8_t GetPolyAreaType(dtPolyRef polyRef) const {
            uint8_t areaId = 0;
            if (polyRef == 0 || dtStatusFailed(pNavMesh->getPolyArea(polyRef, &areaId)) || areaId == 0 || areaId > SR_NAV_MAX_AREA_TYPES) {
                return SR_NAV_NO_AREA;
            }
            return static_cast<uint8_t>(areaId - 1);
        }

        static float_t RandomFloat() {
            const float_t value = SR_UTILS_NS::Random::Instance().Float(0.f, 1.f);
            return value < 1.f ? value : 0.f;
        }
    #endif
    };

    NavMeshQuery::NavMeshQuery() {
        m_areaCosts.fill(1.f);
    }

    NavMeshQuery::~NavMeshQuery() {
        Clear();
    }

    bool NavMeshQuery::Init(const NavMesh& navMesh, uint32_t maxNodes) {
        Clear();

    #ifdef SR_NAVIGATION_USE_RECAST
        if (!navMesh.m_pImpl) {
            SR_ERROR("NavMeshQuery::Init() : navigation mesh is not initialized!");
            return false;
        }

        dtNavMeshQuery* pQuery = dtAllocNavMeshQuery();
        if (!pQuery || dtStatusFailed(pQuery->init(navMesh.m_pImpl->pNavMesh, static_cast<int32_t>(maxNodes)))) {
            SR_ERROR("NavMeshQuery::Init() : failed to initialize a navigation query with {} nodes!", maxNodes);
            dtFreeNavMeshQuery(pQuery);
            return false;
        }

        m_pImpl = new Impl();
        m_pImpl->pQuery = pQuery;
        m_pImpl->pNavMesh = navMesh.m_pImpl->pNavMesh;

        return true;
    #else
        SR_WARN("NavMeshQuery::Init() : navigation is not available, the engine is built without SR_NAVIGATION_USE_RECAST!");
        return false;
    #endif
    }

    void NavMeshQuery::Clear() {
        if (!m_pImpl) {
            return;
        }

    #ifdef SR_NAVIGATION_USE_RECAST
        dtFreeNavMeshQuery(m_pImpl->pQuery);
    #endif

        delete m_pImpl;
        m_pImpl = nullptr;
    }

    bool NavMeshQuery::FindPath(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavPath& path) const {
        SR_TRACY_ZONE;

        path.Clear();

    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return false;
        }

        dtQueryFilter queryFilter;
        m_pImpl->FillFilter(filter, m_areaCosts, queryFilter);

        auto&& query = *m_pImpl->pQuery;

        dtPolyRef startRef = 0;
        dtPolyRef endRef = 0;
        float_t startPoint[3];
        float_t endPoint[3];
        query.findNearestPoly(from.coord, m_searchExtents.coord, &queryFilter, &startRef, startPoint);
        query.findNearestPoly(to.coord, m_searchExtents.coord, &queryFilter, &endRef, endPoint);

        if (startRef == 0 || endRef == 0) {
            return false;
        }

        std::array<dtPolyRef, SR_NAV_MAX_PATH_POLYS> polys;
        int32_t polyCount = 0;
        if (dtStatusFailed(query.findPath(startRef, endRef, startPoint, endPoint, &queryFilter, polys.data(), &polyCount, SR_NAV_MAX_PATH_POLYS)) || polyCount == 0) {
            return false;
        }

        const bool isComplete = polys[polyCount - 1] == endRef;
        if (!isComplete) {
            const std::array<float_t, 3> target = { endPoint[0], endPoint[1], endPoint[2] };
            query.closestPointOnPoly(polys[polyCount - 1], target.data(), endPoint, nullptr);
        }

        std::array<float_t, SR_NAV_MAX_PATH_POINTS * 3> points;
        std::array<uint8_t, SR_NAV_MAX_PATH_POINTS> pointFlags;
        std::array<dtPolyRef, SR_NAV_MAX_PATH_POINTS> pointPolys;
        int32_t pointCount = 0;

        const dtStatus status = query.findStraightPath(startPoint, endPoint, polys.data(), polyCount,
            points.data(), pointFlags.data(), pointPolys.data(), &pointCount, SR_NAV_MAX_PATH_POINTS, DT_STRAIGHTPATH_AREA_CROSSINGS
        );

        if (dtStatusFailed(status) || pointCount == 0) {
            return false;
        }

        path.points.reserve(pointCount);
        for (int32_t i = 0; i < pointCount; ++i) {
            auto&& point = path.points.emplace_back();
            point.position = SR_MATH_NS::FVector3(points[i * 3], points[i * 3 + 1], points[i * 3 + 2]);
            point.area = m_pImpl->GetPolyAreaType(pointPolys[i]);
            point.isLink = (pointFlags[i] & DT_STRAIGHTPATH_OFFMESH_CONNECTION) != 0;
        }

        const bool isTruncated = dtStatusDetail(status, DT_BUFFER_TOO_SMALL);
        path.status = (isComplete && !isTruncated) ? NavPathStatus::Complete : NavPathStatus::Partial;

        return true;
    #else
        return false;
    #endif
    }

    bool NavMeshQuery::FindNearestPoint(const SR_MATH_NS::FVector3& point, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return false;
        }

        dtQueryFilter queryFilter;
        m_pImpl->FillFilter(filter, m_areaCosts, queryFilter);

        dtPolyRef polyRef = 0;
        m_pImpl->pQuery->findNearestPoly(point.coord, m_searchExtents.coord, &queryFilter, &polyRef, result.coord);
        return polyRef != 0;
    #else
        return false;
    #endif
    }

    bool NavMeshQuery::Raycast(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavRaycastHit& hit) const {
        hit = NavRaycastHit();

    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return false;
        }

        dtQueryFilter queryFilter;
        m_pImpl->FillFilter(filter, m_areaCosts, queryFilter);

        auto&& query = *m_pImpl->pQuery;

        dtPolyRef startRef = 0;
        float_t startPoint[3];
        query.findNearestPoly(from.coord, m_searchExtents.coord, &queryFilter, &startRef, startPoint);
        if (startRef == 0) {
            return false;
        }

        float_t fraction = 0.f;
        std::array<dtPolyRef, SR_NAV_MAX_PATH_POLYS> polys;
        int32_t polyCount = 0;
        if (dtStatusFailed(query.raycast(startRef, startPoint, to.coord, &queryFilter, &fraction, hit.normal.coord, polys.data(), &polyCount, SR_NAV_MAX_PATH_POLYS))) {
            return false;
        }

        const SR_MATH_NS::FVector3 start(startPoint[0], startPoint[1], startPoint[2]);

        // Detour возвращает FLT_MAX, если луч дошёл до конца без препятствий
        hit.isHit = fraction <= 1.f;
        hit.fraction = hit.isHit ? fraction : 1.f;
        hit.position = start + (to - start) * hit.fraction;

        if (polyCount > 0) {
            float_t height = hit.position.y;
            if (dtStatusSucceed(query.getPolyHeight(polys[polyCount - 1], hit.position.coord, &height))) {
                hit.position.y = height;
            }
        }

        return true;
    #else
        return false;
    #endif
    }

    bool NavMeshQuery::FindRandomPoint(const SR_MATH_NS::FVector3& center, float_t radius, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || radius <= 0.f) {
            return false;
        }

        dtQueryFilter queryFilter;
        m_pImpl->FillFilter(filter, m_areaCosts, queryFilter);

        auto&& query = *m_pImpl->pQuery;

        dtPolyRef startRef = 0;
        float_t startPoint[3];
        query.findNearestPoly(center.coord, m_searchExtents.coord, &queryFilter, &startRef, startPoint);
        if (startRef == 0) {
            return false;
        }

        dtPolyRef randomRef = 0;
        const dtStatus status = query.findRandomPointAroundCircle(startRef, startPoint, radius, &queryFilter, &Impl::RandomFloat, &randomRef, result.coord);
        return dtStatusSucceed(status) && randomRef != 0;
    #else
        return false;
    #endif
    }
}

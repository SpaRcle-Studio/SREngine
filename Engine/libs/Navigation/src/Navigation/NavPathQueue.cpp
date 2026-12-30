//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavPathQueue.h>
#include <Navigation/Recast/NavCorridorImpl.h>

namespace SR_NAVIGATION_NS {
    static constexpr int32_t SR_NAV_MAX_QUEUE_PATH_POLYS = 256;
    static constexpr int32_t SR_NAV_MAX_QUEUE_PATH_POINTS = 128;
    static constexpr uint32_t SR_NAV_MAX_QUEUE_RESTARTS = 3;
    /// Не больше числа узлов поиска очереди
    static constexpr uint32_t SR_NAV_MAX_REQUEST_ITERATIONS = 4096;

    struct NavPathQueue::Impl {
    #ifdef SR_NAVIGATION_USE_RECAST
        struct Request {
            uint32_t id = 0;
            dtPolyRef startRef = 0;
            dtPolyRef endRef = 0;
            SR_MATH_NS::FVector3 startPosition;
            SR_MATH_NS::FVector3 endPosition;
            dtQueryFilter filter;
            NavPathRequestStatus status = NavPathRequestStatus::Pending;
            uint32_t restarts = 0;
            uint32_t iterations = 0;
            bool isStarted = false;
            SR_UTILS_NS::Vector<dtPolyRef> polys;
            NavPathResultInfo info;
        };

        SR_NODISCARD Request* Find(uint32_t id) {
            for (auto&& request : requests) {
                if (request.id == id) {
                    return &request;
                }
            }
            return nullptr;
        }

        SR_NODISCARD const Request* Find(uint32_t id) const {
            return const_cast<Impl*>(this)->Find(id);
        }

        void Finish(Request& request) {
            SR_TRACY_ZONE;

            request.polys.resize(SR_NAV_MAX_QUEUE_PATH_POLYS);
            int32_t polyCount = 0;
            const dtStatus status = pQuery->finalizeSlicedFindPath(request.polys.data(), &polyCount, SR_NAV_MAX_QUEUE_PATH_POLYS);
            if (dtStatusFailed(status) || polyCount == 0) {
                request.polys.clear();
                request.status = NavPathRequestStatus::Failed;
                return;
            }
            request.polys.resize(polyCount);

            /// Поиск идёт несколько кадров, закрытые узлы в перестроенных за это время тайлах он не перепроверяет
            for (auto&& polyRef : request.polys) {
                if (pNavMesh->isValidPolyRef(polyRef)) {
                    continue;
                }

                request.polys.clear();
                request.isStarted = false;
                request.status = ++request.restarts > SR_NAV_MAX_QUEUE_RESTARTS ? NavPathRequestStatus::Failed : NavPathRequestStatus::Pending;
                return;
            }

            bool isComplete = request.polys.back() == request.endRef && !dtStatusDetail(status, DT_PARTIAL_RESULT);
            request.info.status = isComplete ? NavPathStatus::Complete : NavPathStatus::Partial;
            request.info.end = request.endPosition;
            if (!isComplete) {
                pQuery->closestPointOnPoly(request.polys.back(), request.endPosition.coord, request.info.end.coord, nullptr);
            }

            std::array<float_t, SR_NAV_MAX_QUEUE_PATH_POINTS * 3> points;
            std::array<uint8_t, SR_NAV_MAX_QUEUE_PATH_POINTS> flags;
            std::array<dtPolyRef, SR_NAV_MAX_QUEUE_PATH_POINTS> pointPolys;
            int32_t pointCount = 0;
            const dtStatus straightStatus = pQuery->findStraightPath(request.startPosition.coord, request.info.end.coord, request.polys.data(),
                polyCount, points.data(), flags.data(), pointPolys.data(), &pointCount, SR_NAV_MAX_QUEUE_PATH_POINTS, DT_STRAIGHTPATH_AREA_CROSSINGS
            );

            if (dtStatusFailed(straightStatus) || pointCount == 0) {
                request.polys.clear();
                request.status = NavPathRequestStatus::Failed;
                return;
            }

            if (dtStatusDetail(straightStatus, DT_PARTIAL_RESULT)) {
                isComplete = false;
                request.info.status = NavPathStatus::Partial;
            }

            request.info.length = 0.f;
            request.info.cost = 0.f;
            for (int32_t i = 1; i < pointCount; ++i) {
                const SR_MATH_NS::FVector3 from(points[(i - 1) * 3], points[(i - 1) * 3 + 1], points[(i - 1) * 3 + 2]);
                const SR_MATH_NS::FVector3 to(points[i * 3], points[i * 3 + 1], points[i * 3 + 2]);
                const float_t length = (to - from).Length();

                /// Отрезок от точки i - 1 лежит в полигоне, в который входит точка i - 1
                uint8_t areaId = 0;
                float_t areaCost = 1.f;
                if (dtStatusSucceed(pNavMesh->getPolyArea(pointPolys[i - 1], &areaId))) {
                    areaCost = request.filter.getAreaCost(areaId);
                }

                request.info.length += length;
                request.info.cost += length * areaCost;
            }

            /// Точек больше буфера: остаток пути оценивается прямой до конца
            if (dtStatusDetail(straightStatus, DT_BUFFER_TOO_SMALL)) {
                const SR_MATH_NS::FVector3 last(points[(pointCount - 1) * 3], points[(pointCount - 1) * 3 + 1], points[(pointCount - 1) * 3 + 2]);
                const float_t rest = (request.info.end - last).Length();
                request.info.length += rest;
                request.info.cost += rest;
            }

            request.status = NavPathRequestStatus::Done;
        }

        dtNavMeshQuery* pQuery = nullptr;
        const dtNavMesh* pNavMesh = nullptr;
        SR_UTILS_NS::Vector<Request> requests;
        SR_UTILS_NS::Vector<dtPolyRef> mergedPath;
    #endif
    };

    NavPathQueue::NavPathQueue() {
        m_areaCosts.fill(1.f);
    }

    NavPathQueue::~NavPathQueue() {
        Clear();
    }

    bool NavPathQueue::Init(const NavMesh& navMesh, uint32_t maxNodes) {
        Clear();

    #ifdef SR_NAVIGATION_USE_RECAST
        if (!navMesh.m_pImpl) {
            SR_ERROR("NavPathQueue::Init() : navigation mesh is not initialized!");
            return false;
        }

        dtNavMeshQuery* pQuery = dtAllocNavMeshQuery();
        if (!pQuery || dtStatusFailed(pQuery->init(navMesh.m_pImpl->pNavMesh, static_cast<int32_t>(maxNodes)))) {
            SR_ERROR("NavPathQueue::Init() : failed to initialize a navigation query with {} nodes!", maxNodes);
            dtFreeNavMeshQuery(pQuery);
            return false;
        }

        m_pImpl = new Impl();
        m_pImpl->pQuery = pQuery;
        m_pImpl->pNavMesh = navMesh.m_pImpl->pNavMesh;

        return true;
    #else
        return false;
    #endif
    }

    void NavPathQueue::Clear() {
        if (!m_pImpl) {
            return;
        }

    #ifdef SR_NAVIGATION_USE_RECAST
        dtFreeNavMeshQuery(m_pImpl->pQuery);
    #endif

        delete m_pImpl;
        m_pImpl = nullptr;
    }

    uint32_t NavPathQueue::Request(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return 0;
        }

        Impl::Request request;
        NavMeshQuery::Impl::FillFilter(filter, m_areaCosts, request.filter);

        m_pImpl->pQuery->findNearestPoly(from.coord, m_searchExtents.coord, &request.filter, &request.startRef, request.startPosition.coord);
        m_pImpl->pQuery->findNearestPoly(to.coord, m_searchExtents.coord, &request.filter, &request.endRef, request.endPosition.coord);

        if (request.startRef == 0 || request.endRef == 0) {
            return 0;
        }

        request.id = m_nextId++;
        if (m_nextId == 0) {
            m_nextId = 1;
        }

        m_pImpl->requests.emplace_back(std::move(request));
        return m_pImpl->requests.back().id;
    #else
        return 0;
    #endif
    }

    uint32_t NavPathQueue::Update(uint32_t maxIterations) {
    #ifdef SR_NAVIGATION_USE_RECAST
        SR_TRACY_ZONE;

        if (!m_pImpl) {
            return 0;
        }

        auto&& query = *m_pImpl->pQuery;
        int32_t iterationsLeft = static_cast<int32_t>(maxIterations);

        /// У поискового объекта одно состояние поиска: начатый запрос доводится до конца прежде следующего
        for (auto&& request : m_pImpl->requests) {
            if (iterationsLeft <= 0) {
                break;
            }

            if (request.status != NavPathRequestStatus::Pending) {
                continue;
            }

            if (!request.isStarted) {
                /// Тайл под началом или целью перестроен после Request: ссылки на его полигоны устарели
                if (!m_pImpl->pNavMesh->isValidPolyRef(request.startRef)) {
                    request.startRef = 0;
                    query.findNearestPoly(request.startPosition.coord, m_searchExtents.coord, &request.filter, &request.startRef, request.startPosition.coord);
                }

                if (!m_pImpl->pNavMesh->isValidPolyRef(request.endRef)) {
                    request.endRef = 0;
                    query.findNearestPoly(request.endPosition.coord, m_searchExtents.coord, &request.filter, &request.endRef, request.endPosition.coord);
                }

                const dtStatus status = query.initSlicedFindPath(request.startRef, request.endRef, request.startPosition.coord,
                    request.endPosition.coord, &request.filter
                );

                if (dtStatusFailed(status)) {
                    request.status = NavPathRequestStatus::Failed;
                    continue;
                }

                request.isStarted = true;
                request.iterations = 0;
            }

            const auto requestLeft = static_cast<int32_t>(SR_NAV_MAX_REQUEST_ITERATIONS - request.iterations);
            int32_t iterations = 0;
            const dtStatus status = query.updateSlicedFindPath(SR_MIN(iterationsLeft, requestLeft), &iterations);
            iterationsLeft -= SR_MAX(iterations, 1);
            request.iterations += static_cast<uint32_t>(SR_MAX(iterations, 1));

            if (dtStatusInProgress(status) && request.iterations < SR_NAV_MAX_REQUEST_ITERATIONS) {
                break;
            }

            if (dtStatusFailed(status)) {
                request.status = NavPathRequestStatus::Failed;
                continue;
            }

            m_pImpl->Finish(request);
        }

        return maxIterations - static_cast<uint32_t>(SR_MAX(iterationsLeft, 0));
    #else
        return 0;
    #endif
    }

    void NavPathQueue::Cancel(uint32_t id) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return;
        }

        auto&& requests = m_pImpl->requests;
        for (SR_UTILS_NS::SizeType i = 0; i < requests.size(); ++i) {
            if (requests[i].id == id) {
                requests.erase(requests.begin() + static_cast<int64_t>(i));
                return;
            }
        }
    #endif
    }

    NavPathRequestStatus NavPathQueue::GetStatus(uint32_t id) const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pImpl) {
            if (auto&& pRequest = m_pImpl->Find(id)) {
                return pRequest->status;
            }
        }
    #endif
        return NavPathRequestStatus::Unknown;
    }

    bool NavPathQueue::GetResult(uint32_t id, NavPathResultInfo& info) const {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pImpl) {
            auto&& pRequest = m_pImpl->Find(id);
            if (pRequest && pRequest->status == NavPathRequestStatus::Done) {
                info = pRequest->info;
                return true;
            }
        }
    #endif
        return false;
    }

    bool NavPathQueue::ApplyResult(uint32_t id, NavCorridor& corridor) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl || !corridor.m_pImpl) {
            return false;
        }

        auto&& pRequest = m_pImpl->Find(id);
        if (!pRequest || pRequest->status != NavPathRequestStatus::Done) {
            Cancel(id);
            return false;
        }

        auto&& pathCorridor = corridor.m_pImpl->corridor;
        auto&& polys = pRequest->polys;
        bool isApplied = false;

        /// Пока шёл поиск, агент шёл по старому коридору: новый путь продолжается с общего полигона,
        /// а пройденная часть старого коридора до него остаётся (как dtMergeCorridorStartMoved)
        const int32_t corridorCount = pathCorridor.getPathCount();
        const dtPolyRef* pCorridorPath = pathCorridor.getPath();
        for (int32_t i = 0; i < corridorCount && !isApplied; ++i) {
            for (SR_UTILS_NS::SizeType j = 0; j < polys.size(); ++j) {
                if (polys[j] != pCorridorPath[i]) {
                    continue;
                }

                auto&& mergedPath = m_pImpl->mergedPath;
                mergedPath.clear();
                for (int32_t k = 0; k < i; ++k) {
                    mergedPath.push_back(pCorridorPath[k]);
                }
                for (SR_UTILS_NS::SizeType k = j; k < polys.size() && mergedPath.size() < static_cast<SR_UTILS_NS::SizeType>(SR_NAV_MAX_QUEUE_PATH_POLYS); ++k) {
                    mergedPath.push_back(polys[k]);
                }

                pathCorridor.setCorridor(pRequest->info.end.coord, mergedPath.data(), static_cast<int32_t>(mergedPath.size()));
                corridor.m_pImpl->hasPath = true;
                isApplied = true;
                break;
            }
        }

        /// Точка на ребре полигонов: поиск ближайшего полигона с другой коробкой выбирает соседний полигон.
        /// Агент на месте начала пути - коридор начинается с первого полигона пути
        if (!isApplied && !polys.empty()) {
            const SR_MATH_NS::FVector3 position = corridor.GetPosition();
            const float_t dx = position.x - pRequest->startPosition.x;
            const float_t dy = position.y - pRequest->startPosition.y;
            const float_t dz = position.z - pRequest->startPosition.z;
            if (dx * dx + dz * dz < 0.25f * 0.25f && SR_ABS(dy) < 0.5f) {
                pathCorridor.reset(polys[0], pRequest->startPosition.coord);
                pathCorridor.setCorridor(pRequest->info.end.coord, polys.data(), static_cast<int32_t>(polys.size()));
                corridor.m_pImpl->hasPath = true;
                isApplied = true;
            }
        }

        Cancel(id);
        return isApplied;
    #else
        return false;
    #endif
    }

    uint32_t NavPathQueue::GetPendingCount() const {
        uint32_t count = 0;

    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pImpl) {
            for (auto&& request : m_pImpl->requests) {
                count += request.status == NavPathRequestStatus::Pending ? 1 : 0;
            }
        }
    #endif

        return count;
    }
}

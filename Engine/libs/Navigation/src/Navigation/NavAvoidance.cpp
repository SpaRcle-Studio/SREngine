//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavAvoidance.h>

#ifdef SR_NAVIGATION_USE_RECAST
    #include <DetourCommon.h>
    #include <DetourObstacleAvoidance.h>
#endif

namespace SR_NAVIGATION_NS {
    struct NavAvoidance::Impl {
    #ifdef SR_NAVIGATION_USE_RECAST
        dtObstacleAvoidanceQuery* pQuery = nullptr;
        dtObstacleAvoidanceParams params;
    #endif
    };

    NavAvoidance::~NavAvoidance() {
        Clear();
    }

    bool NavAvoidance::Init(uint32_t maxNeighbors, uint32_t maxSegments) {
        Clear();

    #ifdef SR_NAVIGATION_USE_RECAST
        dtObstacleAvoidanceQuery* pQuery = dtAllocObstacleAvoidanceQuery();
        if (!pQuery || !pQuery->init(static_cast<int32_t>(maxNeighbors), static_cast<int32_t>(maxSegments))) {
            SR_ERROR("NavAvoidance::Init() : failed to initialize an obstacle avoidance query!");
            dtFreeObstacleAvoidanceQuery(pQuery);
            return false;
        }

        m_pImpl = new Impl();
        m_pImpl->pQuery = pQuery;

        /// Значения dtCrowd по умолчанию
        auto&& params = m_pImpl->params;
        params.velBias = 0.4f;
        params.weightDesVel = 2.f;
        params.weightCurVel = 0.75f;
        params.weightSide = 0.75f;
        params.weightToi = 2.5f;
        params.horizTime = 2.5f;
        params.gridSize = 33;
        params.adaptiveDivs = 7;
        params.adaptiveRings = 2;
        params.adaptiveDepth = 5;

        return true;
    #else
        return false;
    #endif
    }

    void NavAvoidance::Clear() {
        if (!m_pImpl) {
            return;
        }

    #ifdef SR_NAVIGATION_USE_RECAST
        dtFreeObstacleAvoidanceQuery(m_pImpl->pQuery);
    #endif

        delete m_pImpl;
        m_pImpl = nullptr;
    }

    void NavAvoidance::Reset() {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pImpl) {
            m_pImpl->pQuery->reset();
        }
    #endif
    }

    void NavAvoidance::AddNeighbor(const SR_MATH_NS::FVector3& position, float_t radius, const SR_MATH_NS::FVector3& velocity,
        const SR_MATH_NS::FVector3& desiredVelocity)
    {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (m_pImpl) {
            m_pImpl->pQuery->addCircle(position.coord, radius, velocity.coord, desiredVelocity.coord);
        }
    #endif
    }

    void NavAvoidance::AddBoundary(const INavFollower& follower, const SR_MATH_NS::FVector3& position) {
    #ifdef SR_NAVIGATION_USE_RECAST
        if (!m_pImpl) {
            return;
        }

        SR_MATH_NS::FVector3 start;
        SR_MATH_NS::FVector3 end;
        for (uint32_t i = 0; i < follower.GetBoundarySegmentCount(); ++i) {
            follower.GetBoundarySegment(i, start, end);
            if (dtTriArea2D(position.coord, start.coord, end.coord) < 0.f) {
                continue;
            }
            m_pImpl->pQuery->addSegment(start.coord, end.coord);
        }
    #endif
    }

    SR_MATH_NS::FVector3 NavAvoidance::Sample(const SR_MATH_NS::FVector3& position, float_t radius, float_t maxSpeed,
        const SR_MATH_NS::FVector3& velocity, const SR_MATH_NS::FVector3& desiredVelocity)
    {
    #ifdef SR_NAVIGATION_USE_RECAST
        SR_TRACY_ZONE;

        if (!m_pImpl || maxSpeed <= 0.f) {
            return desiredVelocity;
        }

        SR_MATH_NS::FVector3 result = desiredVelocity;
        m_pImpl->pQuery->sampleVelocityAdaptive(position.coord, radius, maxSpeed, velocity.coord, desiredVelocity.coord,
            result.coord, &m_pImpl->params
        );
        return result;
    #else
        return desiredVelocity;
    #endif
    }
}

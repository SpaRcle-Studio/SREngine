//
// Created by Monika on 24.12.2026.
//

#include <Engine/Navigation/NavPathSelection.h>

#include <Navigation/NavigationRegion.h>

namespace SR_CORE_NS {
    void NavPathSelection::Start(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation, const SR_MATH_NS::FVector3& destination,
        int32_t currentMode, SR_UTILS_NS::Vector<NavPathCandidate>&& candidates
    ) {
        Cancel(region, generation);

        m_candidates = std::move(candidates);
        m_destination = destination;
        m_generation = generation;
        m_currentMode = currentMode;
        m_nextIndex = 0;
        m_bestCost = 0.f;
        m_bestEndDistance = 0.f;
        m_bestStatus = SR_NAVIGATION_NS::NavPathStatus::NotFound;

        if (m_candidates.empty()) {
            m_status = NavPathSelectionStatus::NotFound;
            return;
        }

        const float_t minAreaCost = region.GetMinAreaCost();
        for (SR_UTILS_NS::SizeType i = 1; i < m_candidates.size(); ++i) {
            for (SR_UTILS_NS::SizeType j = i; j > 0 && GetLowerBound(m_candidates[j], minAreaCost) < GetLowerBound(m_candidates[j - 1], minAreaCost); --j) {
                const NavPathCandidate candidate = m_candidates[j];
                m_candidates[j] = m_candidates[j - 1];
                m_candidates[j - 1] = candidate;
            }
        }

        m_status = NavPathSelectionStatus::Pending;
        StartNextCandidate(region);
    }

    NavPathSelectionStatus NavPathSelection::Update(SR_NAVIGATION_NS::NavigationRegion& region) {
        if (m_status == NavPathSelectionStatus::Pending && m_requestId != 0) {
            ProcessRequest(region);
        }

        return m_status;
    }

    void NavPathSelection::Cancel(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation) {
        if (generation == m_generation) {
            CancelRequest(region, m_requestIndex, m_requestId);
            CancelRequest(region, m_bestIndex, m_bestRequestId);
        }

        Forget();
    }

    void NavPathSelection::Forget() {
        m_requestId = 0;
        m_bestRequestId = 0;
        m_candidates.clear();
        m_status = NavPathSelectionStatus::Idle;
    }

    bool NavPathSelection::Apply(SR_NAVIGATION_NS::NavigationRegion& region, SR_NAVIGATION_NS::INavFollower& follower) {
        if (m_status != NavPathSelectionStatus::Found || m_bestRequestId == 0) {
            return false;
        }

        auto&& pLayer = region.GetLayer(GetBest().agentType);
        const uint32_t requestId = m_bestRequestId;
        m_bestRequestId = 0;
        m_status = NavPathSelectionStatus::Idle;

        return pLayer && pLayer->ApplyPathResult(requestId, follower);
    }

    float_t NavPathSelection::GetLowerBound(const NavPathCandidate& candidate, float_t minAreaCost) const {
        const float_t straight = (m_destination - candidate.from).Length() * minAreaCost;
        return straight / candidate.speed * candidate.costMultiplier + (candidate.mode != m_currentMode ? candidate.transitionCost : 0.f);
    }

    void NavPathSelection::StartNextCandidate(SR_NAVIGATION_NS::NavigationRegion& region) {
        const float_t minAreaCost = region.GetMinAreaCost();

        while (m_nextIndex < m_candidates.size()) {
            const uint32_t index = m_nextIndex++;
            auto&& candidate = m_candidates[index];

            if (m_bestRequestId != 0 && m_bestStatus == SR_NAVIGATION_NS::NavPathStatus::Complete && GetLowerBound(candidate, minAreaCost) >= m_bestCost) {
                break;
            }

            auto&& pLayer = region.GetLayer(candidate.agentType);
            m_requestId = pLayer ? pLayer->RequestPath(candidate.from, m_destination, SR_NAVIGATION_NS::NavQueryFilter()) : 0;
            if (m_requestId != 0) {
                m_requestIndex = index;
                return;
            }
        }

        m_nextIndex = static_cast<uint32_t>(m_candidates.size());
        m_status = m_bestRequestId != 0 ? NavPathSelectionStatus::Found : NavPathSelectionStatus::NotFound;
    }

    void NavPathSelection::ProcessRequest(SR_NAVIGATION_NS::NavigationRegion& region) {
        auto&& candidate = m_candidates[m_requestIndex];
        auto&& pLayer = region.GetLayer(candidate.agentType);
        if (!pLayer) {
            m_requestId = 0;
            StartNextCandidate(region);
            return;
        }

        const SR_NAVIGATION_NS::NavPathRequestStatus status = pLayer->GetPathStatus(m_requestId);
        if (status == SR_NAVIGATION_NS::NavPathRequestStatus::Pending) {
            return;
        }

        const uint32_t requestId = m_requestId;
        m_requestId = 0;

        SR_NAVIGATION_NS::NavPathResultInfo info;
        if (status != SR_NAVIGATION_NS::NavPathRequestStatus::Done || !pLayer->GetPathResult(requestId, info)) {
            pLayer->CancelPath(requestId);
            StartNextCandidate(region);
            return;
        }

        const float_t cost = info.cost / candidate.speed * candidate.costMultiplier + (candidate.mode != m_currentMode ? candidate.transitionCost : 0.f);
        const float_t endDistance = (info.end - m_destination).Length();
        const bool isComplete = info.status == SR_NAVIGATION_NS::NavPathStatus::Complete;
        const bool isBestComplete = m_bestStatus == SR_NAVIGATION_NS::NavPathStatus::Complete;

        bool isBetter = m_bestRequestId == 0;
        if (!isBetter && isComplete != isBestComplete) {
            isBetter = isComplete;
        }
        else if (!isBetter && isComplete) {
            isBetter = cost < m_bestCost;
        }
        else if (!isBetter) {
            isBetter = endDistance < m_bestEndDistance - 0.01f || (SR_EQUALS_T(endDistance, m_bestEndDistance, 0.01f) && cost < m_bestCost);
        }

        if (!isBetter) {
            pLayer->CancelPath(requestId);
            StartNextCandidate(region);
            return;
        }

        CancelRequest(region, m_bestIndex, m_bestRequestId);

        m_bestRequestId = requestId;
        m_bestIndex = m_requestIndex;
        m_bestCost = cost;
        m_bestEndDistance = endDistance;
        m_bestStatus = info.status;

        StartNextCandidate(region);
    }

    void NavPathSelection::CancelRequest(SR_NAVIGATION_NS::NavigationRegion& region, uint32_t candidateIndex, uint32_t& requestId) {
        if (requestId != 0 && candidateIndex < m_candidates.size()) {
            if (auto&& pLayer = region.GetLayer(m_candidates[candidateIndex].agentType)) {
                pLayer->CancelPath(requestId);
            }
        }
        requestId = 0;
    }
}

//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_PATH_SELECTION_H
#define SR_ENGINE_NAVIGATION_NAV_PATH_SELECTION_H

#include <Engine/stdInclude.h>

#include <Navigation/NavTypes.h>

namespace SR_NAVIGATION_NS {
    class NavigationRegion;
    class INavFollower;
}

namespace SR_CORE_NS {
    /// Режим агента, в котором ищется путь: тип агента региона и цена времени пути в нём
    struct NavPathCandidate {
        int32_t mode = -1;
        uint32_t agentType = 0;
        float_t speed = 0.f;
        float_t costMultiplier = 1.f;
        /// добавка, если режим не текущий
        float_t transitionCost = 0.f;
        /// начало пути в координатах региона
        SR_MATH_NS::FVector3 from;
    };

    enum class NavPathSelectionStatus : uint8_t {
        Idle,
        Pending,
        Found,
        NotFound
    };

    /// Выбор режима с самым дешёвым путём через очереди путей слоёв региона. Номера запросов принадлежат очередям
    /// поколения региона, с которым начат выбор
    class NavPathSelection {
    public:
        void Start(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation, const SR_MATH_NS::FVector3& destination, int32_t currentMode,
            SR_UTILS_NS::Vector<NavPathCandidate>&& candidates);
        SR_NODISCARD NavPathSelectionStatus Update(SR_NAVIGATION_NS::NavigationRegion& region);
        /// Запросы в очередях другого поколения не отменяются: их номера принадлежат другим агентам
        void Cancel(SR_NAVIGATION_NS::NavigationRegion& region, uint64_t generation);
        /// Забывает запросы без отмены: их очереди уже удалены вместе с регионом
        void Forget();

        SR_NODISCARD bool IsPending() const noexcept { return m_status == NavPathSelectionStatus::Pending; }
        SR_NODISCARD NavPathSelectionStatus GetStatus() const noexcept { return m_status; }

        /// Найденный путь (Found)
        SR_NODISCARD const NavPathCandidate& GetBest() const noexcept { return m_candidates[m_bestIndex]; }
        SR_NODISCARD SR_NAVIGATION_NS::NavPathStatus GetBestPathStatus() const noexcept { return m_bestStatus; }
        /// Ставит найденный путь ведущему; false - ведущий ушёл от начала пути. Выбор после этого Idle
        bool Apply(SR_NAVIGATION_NS::NavigationRegion& region, SR_NAVIGATION_NS::INavFollower& follower);

    private:
        SR_NODISCARD float_t GetLowerBound(const NavPathCandidate& candidate, float_t minAreaCost) const;
        void StartNextCandidate(SR_NAVIGATION_NS::NavigationRegion& region);
        void ProcessRequest(SR_NAVIGATION_NS::NavigationRegion& region);
        void CancelRequest(SR_NAVIGATION_NS::NavigationRegion& region, uint32_t candidateIndex, uint32_t& requestId);

    private:
        SR_UTILS_NS::Vector<NavPathCandidate> m_candidates;
        SR_MATH_NS::FVector3 m_destination;
        uint64_t m_generation = 0;
        int32_t m_currentMode = -1;
        uint32_t m_nextIndex = 0;

        uint32_t m_requestId = 0;
        uint32_t m_requestIndex = 0;
        uint32_t m_bestRequestId = 0;
        uint32_t m_bestIndex = 0;
        float_t m_bestCost = 0.f;
        float_t m_bestEndDistance = 0.f;
        SR_NAVIGATION_NS::NavPathStatus m_bestStatus = SR_NAVIGATION_NS::NavPathStatus::NotFound;

        NavPathSelectionStatus m_status = NavPathSelectionStatus::Idle;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_PATH_SELECTION_H

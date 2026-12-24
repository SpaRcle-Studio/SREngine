//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_PATH_QUEUE_H
#define SR_ENGINE_NAVIGATION_NAV_PATH_QUEUE_H

#include <Navigation/NavCorridor.h>

namespace SR_NAVIGATION_NS {
    enum class NavPathRequestStatus : uint8_t {
        /// запроса нет: не создан, применён или отменён
        Unknown,
        Pending,
        Done,
        Failed
    };

    struct NavPathResultInfo {
        NavPathStatus status = NavPathStatus::NotFound;
        /// длина пути по прямым отрезкам
        float_t length = 0.f;
        /// длина, умноженная на стоимость областей отрезков
        float_t cost = 0.f;
        /// цель или ближайшая к ней достижимая точка
        SR_MATH_NS::FVector3 end;
    };

    /// Очередь поиска путей по одной NavMesh с бюджетом итераций A* за Update. Запросы идут по одному в порядке
    /// создания, у очереди свой поисковый объект Detour, поэтому синхронные запросы NavMeshQuery ей не мешают.
    /// Готовый путь живёт до ApplyResult или Cancel. Не потокобезопасна, тайлы NavMesh нельзя менять во время Update
    class SR_NAVIGATION_DLL_API NavPathQueue final : public SR_UTILS_NS::NonCopyable {
        struct Impl;
    public:
        NavPathQueue();
        ~NavPathQueue() override;

    public:
        bool Init(const NavMesh& navMesh, uint32_t maxNodes = 4096);
        void Clear();

        void SetAreaCosts(const std::array<float_t, SR_NAV_MAX_AREA_TYPES>& costs) noexcept { m_areaCosts = costs; }
        void SetSearchExtents(const SR_MATH_NS::FVector3& halfExtents) noexcept { m_searchExtents = halfExtents; }

        /// 0 - начало или цель не на сетке
        SR_NODISCARD uint32_t Request(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter);
        void Update(uint32_t maxIterations);
        void Cancel(uint32_t id);

        SR_NODISCARD NavPathRequestStatus GetStatus(uint32_t id) const;
        SR_NODISCARD bool GetResult(uint32_t id, NavPathResultInfo& info) const;
        /// Ставит готовый путь в коридор той же NavMesh начиная с полигона коридора и удаляет запрос.
        /// false - пути нет или полигона коридора в нём нет и коридор далеко от начала пути (агент ушёл, пока путь искался)
        bool ApplyResult(uint32_t id, NavCorridor& corridor);

        SR_NODISCARD uint32_t GetPendingCount() const;

    private:
        Impl* m_pImpl = nullptr;
        std::array<float_t, SR_NAV_MAX_AREA_TYPES> m_areaCosts;
        SR_MATH_NS::FVector3 m_searchExtents = SR_MATH_NS::FVector3(2.f, 4.f, 2.f);
        uint32_t m_nextId = 1;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_PATH_QUEUE_H

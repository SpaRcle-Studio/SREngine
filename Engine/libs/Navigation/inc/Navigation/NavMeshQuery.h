//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_MESH_QUERY_H
#define SR_ENGINE_NAVIGATION_NAV_MESH_QUERY_H

#include <Navigation/NavMesh.h>
#include <Navigation/NavTypes.h>

namespace SR_NAVIGATION_NS {
    /// Запросы к одной NavMesh в её координатах. Не потокобезопасен: свой экземпляр на поток.
    /// Тайлы NavMesh нельзя менять во время запроса
    class SR_NAVIGATION_DLL_API NavMeshQuery final : public SR_UTILS_NS::NonCopyable {
        friend class NavCorridor;
        friend class NavPathQueue;
        struct Impl;
    public:
        NavMeshQuery();
        ~NavMeshQuery() override;

    public:
        bool Init(const NavMesh& navMesh, uint32_t maxNodes = 2048);
        void Clear();

        /// Стоимость типов областей (NavAreaTypeInfo::cost), фильтр запроса умножает её
        void SetAreaCosts(const std::array<float_t, SR_NAV_MAX_AREA_TYPES>& costs) noexcept { m_areaCosts = costs; }
        /// Половина размера коробки поиска ближайшего полигона к точке запроса
        void SetSearchExtents(const SR_MATH_NS::FVector3& halfExtents) noexcept { m_searchExtents = halfExtents; }

        SR_NODISCARD bool IsValid() const noexcept { return m_pImpl != nullptr; }
        SR_NODISCARD const std::array<float_t, SR_NAV_MAX_AREA_TYPES>& GetAreaCosts() const noexcept { return m_areaCosts; }
        SR_NODISCARD const SR_MATH_NS::FVector3& GetSearchExtents() const noexcept { return m_searchExtents; }

        bool FindPath(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavPath& path) const;
        SR_NODISCARD bool FindNearestPoint(const SR_MATH_NS::FVector3& point, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const;
        /// false - начало луча не на сетке
        SR_NODISCARD bool Raycast(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavRaycastHit& hit) const;
        /// Точка, связанная по сетке с ближайшей к center, на расстоянии до radius
        SR_NODISCARD bool FindRandomPoint(const SR_MATH_NS::FVector3& center, float_t radius, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const;

    private:
        Impl* m_pImpl = nullptr;
        std::array<float_t, SR_NAV_MAX_AREA_TYPES> m_areaCosts;
        SR_MATH_NS::FVector3 m_searchExtents = SR_MATH_NS::FVector3(2.f, 4.f, 2.f);

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_MESH_QUERY_H

//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_CORRIDOR_H
#define SR_ENGINE_NAVIGATION_NAV_CORRIDOR_H

#include <Navigation/NavLayer.h>
#include <Navigation/NavMeshQuery.h>

namespace SR_NAVIGATION_NS {
    /// Коридор агента по одной NavMesh: цепочка полигонов от агента до цели, по ней срезаются углы и ведётся движение.
    /// Все точки - в координатах сетки. Полигоны коридора становятся недействительными при перестройке их тайла:
    /// IsValid это проверяет, коридор тогда строится заново. Как INavFollower работает со слоем RecastNavLayer
    class SR_NAVIGATION_DLL_API NavCorridor final : public INavFollower {
        friend class NavPathQueue;
        struct Impl;
    public:
        NavCorridor();
        ~NavCorridor() override;

    public:
        bool Init(uint32_t maxPolys = 256);
        void Clear();

        SR_NODISCARD SR_UTILS_NS::StringAtom GetBackendName() const override;
        bool Reset(const INavLayer& layer, const SR_MATH_NS::FVector3& position, const SR_MATH_NS::FVector3& extents, const NavQueryFilter& filter) override;
        bool MovePosition(const INavLayer& layer, const SR_MATH_NS::FVector3& position, const NavQueryFilter& filter) override;
        SR_NODISCARD bool IsValid(const INavLayer& layer, const NavQueryFilter& filter) const override;
        uint32_t FindCorners(const INavLayer& layer, const NavQueryFilter& filter, std::span<NavCorner> corners) const override;
        bool MoveOverLink(const INavLayer& layer, const NavCorner& corner, SR_MATH_NS::FVector3& start, SR_MATH_NS::FVector3& end) override;
        void OptimizeVisibility(const INavLayer& layer, const NavQueryFilter& filter, const SR_MATH_NS::FVector3& next, float_t range) override;
        void UpdateBoundary(const INavLayer& layer, const NavQueryFilter& filter, float_t range) override;

        /// Коридор из одного полигона под точкой; false - в коробке extents вокруг точки сетки нет
        bool Reset(const NavMeshQuery& query, const SR_MATH_NS::FVector3& position, const SR_MATH_NS::FVector3& extents, const NavQueryFilter& filter);
        /// Отменяет путь, агент остаётся на своём полигоне
        void ClearPath() override;
        /// Ведёт агента по поверхности к точке, позиция коридора - ближайшая достижимая к ней. false - коридора нет
        bool MovePosition(const NavMeshQuery& query, const SR_MATH_NS::FVector3& position, const NavQueryFilter& filter);
        /// Полигоны коридора на lookAhead вперёд есть в сетке и проходят фильтр
        SR_NODISCARD bool IsValid(const NavMeshQuery& query, const NavQueryFilter& filter, uint32_t lookAhead = 10) const;

        /// Ближайшие углы пути от позиции коридора, не больше corners.size(). Углы ближе 1 см отбрасываются,
        /// поэтому у дошедшего до цели агента углов нет. Углов нет и при недействительном первом или последнем полигоне
        /// коридора (тайл перестроен): прибытие различается расстоянием до GetTarget
        uint32_t FindCorners(const NavMeshQuery& query, const NavQueryFilter& filter, std::span<NavCorner> corners) const;
        /// Коридор переходит за связь угла-связи: позиция - конец связи, путь продолжается от него. start и end - концы
        /// связи в направлении движения. false - связи нет в коридоре или её тайл перестроен. Близость к началу проверяет вызывающий
        bool MoveOverLink(const NavMeshQuery& query, const NavCorner& corner, SR_MATH_NS::FVector3& start, SR_MATH_NS::FVector3& end);
        /// Срезает путь напрямую к next, если по сетке до него видно на range
        void OptimizeVisibility(const NavMeshQuery& query, const NavQueryFilter& filter, const SR_MATH_NS::FVector3& next, float_t range);

        /// Края сетки вокруг позиции для обхода; обновляется, если агент отошёл на четверть range или полигоны пропали
        void UpdateBoundary(const NavMeshQuery& query, const NavQueryFilter& filter, float_t range);
        SR_NODISCARD uint32_t GetBoundarySegmentCount() const override;
        void GetBoundarySegment(uint32_t index, SR_MATH_NS::FVector3& start, SR_MATH_NS::FVector3& end) const override;

        SR_NODISCARD bool IsOnMesh() const override;
        /// У коридора больше одного полигона или цель вне полигона агента
        SR_NODISCARD bool HasPath() const override;
        SR_NODISCARD SR_MATH_NS::FVector3 GetPosition() const override;
        SR_NODISCARD SR_MATH_NS::FVector3 GetTarget() const override;
        /// SR_NAV_NO_AREA - коридора нет
        SR_NODISCARD uint8_t GetArea(const NavMeshQuery& query) const;

    private:
        Impl* m_pImpl = nullptr;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_CORRIDOR_H

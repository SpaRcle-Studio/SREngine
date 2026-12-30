//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_LAYER_H
#define SR_ENGINE_NAVIGATION_NAV_LAYER_H

#include <Navigation/NavTypes.h>

#include <Utils/Common/NonCopyable.h>
#include <Utils/Types/Function.h>

namespace SR_NAVIGATION_NS {
    class NavTileData;
    class INavFollower;
    struct NavConvexVolume;

    struct NavCorner {
        SR_MATH_NS::FVector3 position;
        /// индекс типа области у отрезка, ведущего к углу
        uint8_t area = SR_NAV_NO_AREA;
        /// последний угол - цель пути
        bool isEnd = false;
        /// угол - начало связи; углов после него нет
        bool isLink = false;
        /// ссылка бэкенда на элемент пути, в который ведёт угол (у связи - сама связь)
        uint64_t handle = 0;
    };

    /// Навигация одного типа агента в регионе: тайлы, запросы и очередь путей в координатах региона. Реализация
    /// зависит от вида передвижения типа агента (NavMovementType). Не потокобезопасна, кроме сборки тайла бэкендом
    class SR_NAVIGATION_DLL_API INavLayer : public SR_UTILS_NS::NonCopyable {
    public:
        ~INavLayer() override = default;

    public:
        /// Ведущий (INavFollower) работает только со слоем своего бэкенда
        SR_NODISCARD virtual SR_UTILS_NS::StringAtom GetBackendName() const = 0;

        SR_NODISCARD virtual float_t GetTileSize() const = 0;
        SR_NODISCARD virtual SR_MATH_NS::FVector3 GetTileOrigin() const = 0;
        /// 0 - без ограничения
        SR_NODISCARD virtual uint32_t GetMaxPolysPerTile() const = 0;
        void GetTileCoord(const SR_MATH_NS::FVector3& position, int32_t& tileX, int32_t& tileZ) const;

        /// Заменяет тайл с координатами данных; пустые данные тайл не добавляют. Слой занимает данные
        virtual bool SetTile(NavTileData&& data) = 0;
        virtual void RemoveTile(int32_t tileX, int32_t tileZ) = 0;
        SR_NODISCARD virtual bool HasTile(int32_t tileX, int32_t tileZ) const = 0;
        SR_NODISCARD virtual uint32_t GetTileCount() const = 0;
        /// isBorder - за ребром нет полигона
        virtual void ForEachTileEdge(int32_t tileX, int32_t tileZ,
            const SR_HTYPES_NS::Function<void(const SR_MATH_NS::FVector3&, const SR_MATH_NS::FVector3&, bool isBorder)>& callback) const = 0;
        /// Элементы области объёма закрываются для запросов или открываются без перестройки; перестроенный тайл открыт
        virtual uint32_t SetVolumePassable(const NavConvexVolume& volume, bool isPassable) = 0;
        virtual uint32_t SetVolumePassable(const NavConvexVolume& volume, bool isPassable, int32_t tileX, int32_t tileZ) = 0;

        virtual bool FindPath(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavPath& path) const = 0;
        SR_NODISCARD virtual bool FindNearestPoint(const SR_MATH_NS::FVector3& point, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const = 0;
        SR_NODISCARD virtual bool Raycast(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavRaycastHit& hit) const = 0;
        SR_NODISCARD virtual bool FindRandomPoint(const SR_MATH_NS::FVector3& center, float_t radius, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const = 0;

        /// Очередь путей (NavPathQueue): 0 - начало или цель не на сетке
        SR_NODISCARD virtual uint32_t RequestPath(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter) = 0;
        /// Возвращает потраченные итерации
        virtual uint32_t UpdatePaths(uint32_t maxIterations) = 0;
        virtual void CancelPath(uint32_t id) = 0;
        SR_NODISCARD virtual NavPathRequestStatus GetPathStatus(uint32_t id) const = 0;
        SR_NODISCARD virtual bool GetPathResult(uint32_t id, NavPathResultInfo& info) const = 0;
        /// Ставит готовый путь ведущему и удаляет запрос; false - пути нет или ведущий ушёл от его начала
        virtual bool ApplyPathResult(uint32_t id, INavFollower& follower) = 0;
        SR_NODISCARD virtual uint32_t GetPendingPathCount() const = 0;

        /// Новый ведущий этого бэкенда; владеет вызывающий
        SR_NODISCARD virtual INavFollower* CreateFollower() const = 0;

    };

    /// Ведение агента по пути в слое: позиция на сетке, путь до цели, углы для движения, края для обхода.
    /// Хранит только ссылки бэкенда: слой передаётся в каждый вызов, и после перестройки тайлов или пересоздания
    /// региона ведущий не обращается к удалённым данным - его ссылки проверяются
    class SR_NAVIGATION_DLL_API INavFollower : public SR_UTILS_NS::NonCopyable {
    public:
        ~INavFollower() override = default;

    public:
        SR_NODISCARD virtual SR_UTILS_NS::StringAtom GetBackendName() const = 0;

        /// Путь из одного элемента под точкой; false - в коробке extents вокруг точки сетки нет
        virtual bool Reset(const INavLayer& layer, const SR_MATH_NS::FVector3& position, const SR_MATH_NS::FVector3& extents, const NavQueryFilter& filter) = 0;
        /// Отменяет путь, агент остаётся на месте
        virtual void ClearPath() = 0;
        /// Позиция - ближайшая достижимая по поверхности к точке. false - пути нет
        virtual bool MovePosition(const INavLayer& layer, const SR_MATH_NS::FVector3& position, const NavQueryFilter& filter) = 0;
        /// Ближайшая часть пути есть в сетке и проходит фильтр
        SR_NODISCARD virtual bool IsValid(const INavLayer& layer, const NavQueryFilter& filter) const = 0;
        /// Ближайшие углы пути. Углов нет у дошедшего до цели и у недействительного пути: прибытие различается
        /// расстоянием до GetTarget
        virtual uint32_t FindCorners(const INavLayer& layer, const NavQueryFilter& filter, std::span<NavCorner> corners) const = 0;
        /// Переход за связь угла-связи: позиция - конец связи. Близость к началу проверяет вызывающий
        virtual bool MoveOverLink(const INavLayer& layer, const NavCorner& corner, SR_MATH_NS::FVector3& start, SR_MATH_NS::FVector3& end) = 0;
        /// Срезает путь напрямую к next, если до него видно на range и срез не дороже
        virtual void OptimizeVisibility(const INavLayer& layer, const NavQueryFilter& filter, const SR_MATH_NS::FVector3& next, float_t range) = 0;
        /// Края сетки вокруг позиции для обхода
        virtual void UpdateBoundary(const INavLayer& layer, const NavQueryFilter& filter, float_t range) = 0;
        SR_NODISCARD virtual uint32_t GetBoundarySegmentCount() const = 0;
        virtual void GetBoundarySegment(uint32_t index, SR_MATH_NS::FVector3& start, SR_MATH_NS::FVector3& end) const = 0;

        SR_NODISCARD virtual bool IsOnMesh() const = 0;
        SR_NODISCARD virtual bool HasPath() const = 0;
        SR_NODISCARD virtual SR_MATH_NS::FVector3 GetPosition() const = 0;
        SR_NODISCARD virtual SR_MATH_NS::FVector3 GetTarget() const = 0;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_LAYER_H

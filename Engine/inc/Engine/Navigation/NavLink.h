//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_LINK_H
#define SR_ENGINE_NAVIGATION_NAV_LINK_H

#include <Engine/stdInclude.h>

#include <Utils/ECS/Component.h>
#include <Utils/Math/AABB.h>

namespace SR_CORE_NS {
    class NavigationSystem;

    /// Связь сетки навигации от объекта до точки end в его осях: прыжок, спуск, лестница - переход, которого нет
    /// по поверхности. Концы ищут полигон в радиусе radius. Агент у начала связи получает OnNavigationLinkReached
    /// и проходит её сам по прямой или ждёт NavAgent::CompleteLink (NavAgent::autoTraverseLinks)
    /// @category(World)
    class NavLink : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        friend class NavigationSystem;
        SR_CLASS()
    public:
        void OnEnable() override;
        void OnDisable() override;
        void OnDestroy() override;
        void OnMatrixDirty() override;
        void OnOriginShifted(const SR_MATH_NS::FVector3& delta) override;

        SR_NODISCARD bool ExecuteInEditMode() const override { return true; }

        /// @method @evaluate
        SR_NODISCARD SR_MATH_NS::FVector3 GetWorldStart() const;
        /// @method @evaluate
        SR_NODISCARD SR_MATH_NS::FVector3 GetWorldEnd() const;
        SR_NODISCARD SR_MATH_NS::AABB GetWorldBounds() const;

        /// Сетка перестраивается в старых и новых границах связи
        void MarkChanged();

    private:
        void Register();
        void Unregister();

    private:
        /// @property @onChanged(MarkChanged) @tooltip(Конец связи в осях объекта, м)
        SR_MATH_NS::FVector3 m_end = SR_MATH_NS::FVector3(0.f, 0.f, 2.f);
        /// @property @onChanged(MarkChanged) @range(0.05f, 10.f) @tooltip(Радиус поиска полигона у концов, м)
        float_t m_radius = 0.5f;
        /// @property @onChanged(MarkChanged) @tooltip(Связь проходится в обе стороны)
        bool m_isBidirectional = true;
        /// @property @onChanged(MarkChanged) @tooltip(Тип области из настроек навигации; пусто - первый проходимый)
        SR_UTILS_NS::StringAtom m_areaType;

        SR_WORLD_NS::Scene* m_pRegisteredScene = nullptr;
        /// Мировые концы и границы, по которым сетка собрана; сдвигаются с FloatingOrigin
        SR_MATH_NS::FVector3 m_appliedStart;
        SR_MATH_NS::FVector3 m_appliedEnd;
        SR_MATH_NS::AABB m_appliedBounds;
        bool m_hasAppliedBounds = false;
        /// Трансформ изменился: сетка перестраивается, если сдвинулись концы
        bool m_isDirty = true;
        /// Свойства изменились: сетка перестраивается всегда
        bool m_isPropertiesDirty = true;
        bool m_isTooLongWarned = false;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_LINK_H

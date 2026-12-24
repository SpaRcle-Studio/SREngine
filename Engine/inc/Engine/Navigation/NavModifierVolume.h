//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_MODIFIER_VOLUME_H
#define SR_ENGINE_NAVIGATION_NAV_MODIFIER_VOLUME_H

#include <Engine/stdInclude.h>

#include <Utils/ECS/Component.h>
#include <Utils/Math/AABB.h>

namespace SR_CORE_NS {
    class NavigationSystem;

    /// Объём, задающий тип области сетки навигации: коробка halfExtents вокруг объекта с его поворотом (без масштаба).
    /// Непроходимый тип области (notWalkable) вырезает сетку, проходимый - меняет стоимость пути по ней.
    /// Закрытый объём (SetPassable(false)) закрывает полигоны своей области без перестройки тайлов: двери, мосты
    /// @category(World)
    class NavModifierVolume : public SR_UTILS_NS::Component {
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

        /// @method
        void SetPassable(bool isPassable);
        /// @method @evaluate
        SR_NODISCARD bool IsPassable() const noexcept { return m_isPassable; }

        void GetWorldCorners(std::array<SR_MATH_NS::FVector3, 8>& corners) const;
        SR_NODISCARD SR_MATH_NS::AABB GetWorldBounds() const;

        /// Сетка перестраивается в старых и новых границах объёма
        void MarkChanged();
        void MarkPassableChanged() { m_isPassableDirty = true; }

    private:
        void Register();
        void Unregister();

    private:
        /// @property @onChanged(MarkChanged) @tooltip(Тип области из настроек навигации)
        SR_UTILS_NS::StringAtom m_areaType = "NotWalkable";
        /// @property @onChanged(MarkChanged) @tooltip(Половина размера коробки в осях объекта, м)
        SR_MATH_NS::FVector3 m_halfExtents = SR_MATH_NS::FVector3(1.f, 1.f, 1.f);
        /// @property @onChanged(MarkPassableChanged) @tooltip(Полигоны области в объёме открыты для агентов)
        bool m_isPassable = true;

        SR_WORLD_NS::Scene* m_pRegisteredScene = nullptr;
        /// Мировые углы и границы, по которым сетка собрана; сдвигаются с FloatingOrigin
        std::array<SR_MATH_NS::FVector3, 8> m_appliedCorners;
        SR_MATH_NS::AABB m_appliedBounds;
        bool m_hasAppliedBounds = false;
        /// Трансформ изменился: сетка перестраивается, если изменились углы
        bool m_isDirty = true;
        /// Свойства изменились: сетка перестраивается всегда
        bool m_isPropertiesDirty = true;
        bool m_isPassableDirty = false;
        bool m_isDefaultAreaWarned = false;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_MODIFIER_VOLUME_H

//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAVIGATION_SETTINGS_H
#define SR_ENGINE_NAVIGATION_NAVIGATION_SETTINGS_H

#include <Navigation/stdInclude.h>

#include <Utils/Resources/Asset.h>

namespace SR_NAVIGATION_NS {
    SR_ENUM_NS_CLASS_T(NavMovementType, uint8_t,
        Ground,
        Swim,
        Fly,
        Climb
    )

    struct SR_NAVIGATION_DLL_API NavAgentTypeInfo : public SR_UTILS_NS::Serializable {
        SR_STRUCT()

        /// @property
        SR_UTILS_NS::StringAtom name;
        /// @property
        NavMovementType movement = NavMovementType::Ground;
        /// @property @tooltip(Радиус агента, м)
        float_t radius = 0.4f;
        /// @property @tooltip(Высота агента, м)
        float_t height = 1.8f;
        /// @property @tooltip(Наибольшая ступенька, на которую агент поднимается без связи, м)
        float_t maxClimb = 0.4f;
        /// @property @tooltip(Наибольший уклон поверхности, градусы)
        float_t maxSlope = 45.f;
        /// @property @tooltip(Размер клетки по горизонтали, м. Рекомендуется от трети до половины радиуса)
        float_t cellSize = 0.2f;
        /// @property @tooltip(Размер клетки по вертикали, м. Рекомендуется половина maxClimb или меньше)
        float_t cellHeight = 0.1f;
        /// @property @tooltip(Сторона тайла, м)
        float_t tileSize = 32.f;
    };

    struct SR_NAVIGATION_DLL_API NavAreaTypeInfo : public SR_UTILS_NS::Serializable {
        SR_STRUCT()

        /// @property
        SR_UTILS_NS::StringAtom name;
        /// @property @tooltip(Множитель стоимости пути по области)
        float_t cost = 1.f;
        /// @property @tooltip(По области нельзя ходить, полигоны не создаются)
        bool notWalkable = false;
    };

    /// Типы агентов и областей проекта (Engine/Configs/Navigation.sras)
    class SR_NAVIGATION_DLL_API NavigationSettings final : public SR_UTILS_NS::Asset {
        SR_CLASS()
        using Super = SR_UTILS_NS::Asset;
    public:
        using Ptr = SR_HTYPES_NS::Ref<NavigationSettings>;

        SR_NODISCARD const NavAgentTypeInfo* FindAgentType(SR_UTILS_NS::StringAtom name) const;
        SR_NODISCARD const NavAreaTypeInfo* FindAreaType(SR_UTILS_NS::StringAtom name) const;

    public:
        /// @property
        SR_UTILS_NS::Vector<NavAgentTypeInfo> agentTypes;
        /// @property
        SR_UTILS_NS::Vector<NavAreaTypeInfo> areaTypes;
    };
}

#endif //SR_ENGINE_NAVIGATION_NAVIGATION_SETTINGS_H

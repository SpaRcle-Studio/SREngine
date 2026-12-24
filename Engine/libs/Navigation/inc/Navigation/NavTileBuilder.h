//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_TILE_BUILDER_H
#define SR_ENGINE_NAVIGATION_NAV_TILE_BUILDER_H

#include <Navigation/NavigationSettings.h>
#include <Navigation/NavTileInput.h>

namespace SR_NAVIGATION_NS {
    /// Собранный тайл Detour. Пустой - в тайле нет полигонов
    class SR_NAVIGATION_DLL_API NavTileData {
        friend class NavTileBuilder;
        friend class NavMesh;
    public:
        NavTileData() = default;
        ~NavTileData();

        NavTileData(NavTileData&& other) noexcept;
        NavTileData& operator=(NavTileData&& other) noexcept;

        NavTileData(const NavTileData&) = delete;
        NavTileData& operator=(const NavTileData&) = delete;

    public:
        SR_NODISCARD bool IsEmpty() const noexcept { return m_pData == nullptr; }
        SR_NODISCARD int32_t GetTileX() const noexcept { return m_tileX; }
        SR_NODISCARD int32_t GetTileZ() const noexcept { return m_tileZ; }

    private:
        void Free();

    private:
        uint8_t* m_pData = nullptr;
        int32_t m_size = 0;
        int32_t m_tileX = 0;
        int32_t m_tileZ = 0;

    };

    struct NavTileBuildConfig {
        NavAgentTypeInfo agentType;
        /// бит i - тип области i непроходим
        uint16_t notWalkableAreaMask = 0;
        /// тип области поверхности, не попавшей в объёмы
        uint8_t defaultArea = 0;
        /// начало сетки тайлов (NavMeshParams::origin)
        SR_MATH_NS::FVector3 origin;
        int32_t tileX = 0;
        int32_t tileZ = 0;
        /// полигонов и связей в тайле не больше (NavMeshParams::maxPolysPerTile); 0 - без ограничения
        uint32_t maxPolys = 0;
    };

    /// Сборка тайла из геометрии. Потокобезопасна: не трогает ничего, кроме аргументов
    class SR_NAVIGATION_DLL_API NavTileBuilder {
    public:
        /// Сторона тайла, кратная клетке: шаг сетки тайлов NavMesh должен быть таким же
        SR_NODISCARD static float_t GetTileWorldSize(const NavAgentTypeInfo& agentType);

        /// false - ошибка параметров или сборки; пустой тайл без полигонов - успех с пустым result
        static bool Build(const NavTileBuildConfig& config, const NavTileInput& input, NavTileData& result);

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_TILE_BUILDER_H

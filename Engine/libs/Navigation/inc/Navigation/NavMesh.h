//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_MESH_H
#define SR_ENGINE_NAVIGATION_NAV_MESH_H

#include <Navigation/stdInclude.h>

#include <Utils/Common/NonCopyable.h>
#include <Utils/Math/Vector3.h>
#include <Utils/Types/Function.h>

namespace SR_NAVIGATION_NS {
    class NavTileData;
    struct NavConvexVolume;

    struct NavMeshParams {
        /// начало сетки тайлов в координатах региона
        SR_MATH_NS::FVector3 origin;
        /// NavTileBuilder::GetTileWorldSize типа агента
        float_t tileSize = 32.f;
        /// оба числа округляются до степени двойки, вместе - не больше 22 бит ссылки на полигон
        uint32_t maxTiles = 1024;
        uint32_t maxPolysPerTile = 4096;
    };

    /// Сетка тайлов одного типа агента. Без SR_NAVIGATION_USE_RECAST Init всегда возвращает false
    class SR_NAVIGATION_DLL_API NavMesh final : public SR_UTILS_NS::NonCopyable {
        friend class NavMeshQuery;
        friend class NavPathQueue;
        struct Impl;
    public:
        ~NavMesh() override;

    public:
        SR_NODISCARD static bool IsSupported() noexcept;

        bool Init(const NavMeshParams& params);
        void Clear();

        /// Заменяет тайл с координатами данных; пустые данные тайл не добавляют. Тайл занимает данные
        bool SetTile(NavTileData&& data);
        bool RemoveTile(int32_t tileX, int32_t tileZ);

        SR_NODISCARD bool HasTile(int32_t tileX, int32_t tileZ) const;
        SR_NODISCARD uint32_t GetTileCount() const;
        SR_NODISCARD uint32_t GetMaxTiles() const;
        SR_NODISCARD bool IsValid() const noexcept { return m_pImpl != nullptr; }
        SR_NODISCARD const NavMeshParams& GetParams() const noexcept { return m_params; }

        void GetTileCoord(const SR_MATH_NS::FVector3& position, int32_t& tileX, int32_t& tileZ) const;
        /// Рёбра полигонов тайла (для отладки); isBorder - за ребром нет полигона
        void ForEachTileEdge(int32_t tileX, int32_t tileZ,
            const SR_HTYPES_NS::Function<void(const SR_MATH_NS::FVector3&, const SR_MATH_NS::FVector3&, bool isBorder)>& callback) const;

        /// Полигоны области объёма, центр которых в объёме, закрываются для запросов (флаги 0) или открываются - без
        /// перестройки тайлов. Перестроенный тайл снова открыт; связи не меняются. Возвращает число полигонов
        uint32_t SetVolumePassable(const NavConvexVolume& volume, bool isPassable);
        uint32_t SetVolumePassable(const NavConvexVolume& volume, bool isPassable, int32_t tileX, int32_t tileZ);

    private:
        Impl* m_pImpl = nullptr;
        NavMeshParams m_params;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_MESH_H

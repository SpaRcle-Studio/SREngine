//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_MESH_H
#define SR_ENGINE_NAVIGATION_NAV_MESH_H

#include <Navigation/stdInclude.h>

#include <Utils/Common/NonCopyable.h>
#include <Utils/Math/Vector3.h>

namespace SR_NAVIGATION_NS {
    struct NavMeshParams {
        /// начало сетки тайлов в координатах региона
        SR_MATH_NS::FVector3 origin;
        float_t tileSize = 32.f;
        /// оба числа округляются до степени двойки, вместе - не больше 22 бит ссылки на полигон
        uint32_t maxTiles = 1024;
        uint32_t maxPolysPerTile = 4096;
    };

    /// Сетка тайлов одного типа агента. Без SR_NAVIGATION_USE_RECAST Init всегда возвращает false
    class SR_NAVIGATION_DLL_API NavMesh final : public SR_UTILS_NS::NonCopyable {
        struct Impl;
    public:
        ~NavMesh() override;

    public:
        SR_NODISCARD static bool IsSupported() noexcept;

        bool Init(const NavMeshParams& params);
        void Clear();

        SR_NODISCARD bool IsValid() const noexcept { return m_pImpl != nullptr; }
        SR_NODISCARD uint32_t GetMaxTiles() const;

    private:
        Impl* m_pImpl = nullptr;
    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_MESH_H

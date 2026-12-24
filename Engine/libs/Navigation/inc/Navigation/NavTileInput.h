//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAV_TILE_INPUT_H
#define SR_ENGINE_NAVIGATION_NAV_TILE_INPUT_H

#include <Navigation/NavTypes.h>

#include <Utils/Math/AABB.h>
#include <Utils/Math/Quaternion.h>

namespace SR_NAVIGATION_NS {
    /// Выпуклый объём, задающий область: многоугольник в плоскости XZ, высота - от minY до maxY
    struct NavConvexVolume {
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> points;
        float_t minY = 0.f;
        float_t maxY = 0.f;
        /// индекс типа области в NavigationSettings
        uint8_t area = 0;
    };

    /// Геометрия для сборки тайла в координатах региона (Y - вверх)
    class SR_NAVIGATION_DLL_API NavTileInput {
    public:
        void Clear();

        void AddTriangles(std::span<const SR_MATH_NS::FVector3> vertices, std::span<const int32_t> indices);
        void AddBox(const SR_MATH_NS::FVector3& center, const SR_MATH_NS::FVector3& halfExtents, const SR_MATH_NS::Quaternion& rotation);
        void AddVolume(NavConvexVolume&& volume);

        SR_NODISCARD bool IsEmpty() const noexcept { return m_indices.empty(); }
        SR_NODISCARD SR_MATH_NS::AABB GetBounds() const noexcept { return m_bounds; }
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetVertices() const noexcept { return m_vertices; }
        SR_NODISCARD const SR_UTILS_NS::Vector<int32_t>& GetIndices() const noexcept { return m_indices; }
        SR_NODISCARD const SR_UTILS_NS::Vector<NavConvexVolume>& GetVolumes() const noexcept { return m_volumes; }

    private:
        void AddVertex(const SR_MATH_NS::FVector3& vertex);

    private:
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_vertices;
        SR_UTILS_NS::Vector<int32_t> m_indices;
        SR_UTILS_NS::Vector<NavConvexVolume> m_volumes;
        SR_MATH_NS::AABB m_bounds;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_TILE_INPUT_H

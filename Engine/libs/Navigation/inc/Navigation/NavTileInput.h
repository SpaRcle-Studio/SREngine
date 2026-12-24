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
    struct SR_NAVIGATION_DLL_API NavConvexVolume {
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> points;
        float_t minY = 0.f;
        float_t maxY = 0.f;
        /// индекс типа области в NavigationSettings
        uint8_t area = 0;

        /// Выпуклая оболочка точек в плоскости XZ и их высоты; меньше 3 точек оболочки - пустой объём
        SR_NODISCARD static NavConvexVolume FromPoints(std::span<const SR_MATH_NS::FVector3> points, uint8_t area);
        SR_NODISCARD bool Contains(const SR_MATH_NS::FVector3& point) const;
    };

    /// Связь (off-mesh connection): переход между точками сетки, который не идёт по полигонам - прыжок, лестница.
    /// Связь входит в тайл своей начальной точки, конец соединяется с тайлом, в котором лежит
    struct NavLinkInput {
        SR_MATH_NS::FVector3 start;
        SR_MATH_NS::FVector3 end;
        /// радиус поиска полигона у концов
        float_t radius = 0.5f;
        /// индекс типа области в NavigationSettings
        uint8_t area = 0;
        bool isBidirectional = true;
    };

    /// Геометрия для сборки тайла в координатах региона (Y - вверх)
    class SR_NAVIGATION_DLL_API NavTileInput {
    public:
        void Clear();

        void AddTriangles(std::span<const SR_MATH_NS::FVector3> vertices, std::span<const int32_t> indices);
        void AddBox(const SR_MATH_NS::FVector3& center, const SR_MATH_NS::FVector3& halfExtents, const SR_MATH_NS::Quaternion& rotation);
        void AddVolume(NavConvexVolume&& volume);
        void AddLink(const NavLinkInput& link);

        SR_NODISCARD bool IsEmpty() const noexcept { return m_indices.empty(); }
        SR_NODISCARD SR_MATH_NS::AABB GetBounds() const noexcept { return m_bounds; }
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetVertices() const noexcept { return m_vertices; }
        SR_NODISCARD const SR_UTILS_NS::Vector<int32_t>& GetIndices() const noexcept { return m_indices; }
        SR_NODISCARD const SR_UTILS_NS::Vector<NavConvexVolume>& GetVolumes() const noexcept { return m_volumes; }
        SR_NODISCARD const SR_UTILS_NS::Vector<NavLinkInput>& GetLinks() const noexcept { return m_links; }

    private:
        void AddVertex(const SR_MATH_NS::FVector3& vertex);

    private:
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_vertices;
        SR_UTILS_NS::Vector<int32_t> m_indices;
        SR_UTILS_NS::Vector<NavConvexVolume> m_volumes;
        SR_UTILS_NS::Vector<NavLinkInput> m_links;
        SR_MATH_NS::AABB m_bounds;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAV_TILE_INPUT_H

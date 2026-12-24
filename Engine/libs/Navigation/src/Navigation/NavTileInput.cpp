//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavTileInput.h>

namespace SR_NAVIGATION_NS {
    void NavTileInput::Clear() {
        m_vertices.clear();
        m_indices.clear();
        m_volumes.clear();
        m_bounds = SR_MATH_NS::AABB();
    }

    void NavTileInput::AddTriangles(std::span<const SR_MATH_NS::FVector3> vertices, std::span<const int32_t> indices) {
        if (indices.size() % 3 != 0) {
            SR_ERROR("NavTileInput::AddTriangles() : indices count {} is not a multiple of 3!", indices.size());
            return;
        }

        const auto firstVertex = static_cast<int32_t>(m_vertices.size());

        for (auto&& index : indices) {
            if (index < 0 || static_cast<SR_UTILS_NS::SizeType>(index) >= vertices.size()) {
                SR_ERROR("NavTileInput::AddTriangles() : index {} is out of range, vertices count: {}!", index, vertices.size());
                return;
            }
        }

        m_vertices.reserve(m_vertices.size() + vertices.size());
        for (auto&& vertex : vertices) {
            AddVertex(vertex);
        }

        m_indices.reserve(m_indices.size() + indices.size());
        for (auto&& index : indices) {
            m_indices.push_back(firstVertex + index);
        }
    }

    void NavTileInput::AddBox(const SR_MATH_NS::FVector3& center, const SR_MATH_NS::FVector3& halfExtents, const SR_MATH_NS::Quaternion& rotation) {
        std::array<SR_MATH_NS::FVector3, 8> corners;
        for (int32_t i = 0; i < 8; ++i) {
            const SR_MATH_NS::FVector3 corner(
                (i & 1) ? halfExtents.x : -halfExtents.x,
                (i & 2) ? halfExtents.y : -halfExtents.y,
                (i & 4) ? halfExtents.z : -halfExtents.z
            );
            corners[i] = center + rotation * corner;
        }

        // Recast берёт уклон из нормали (v1 - v0) x (v2 - v0): нормали граней должны смотреть наружу, иначе верх коробки непроходим
        static constexpr std::array<int32_t, 36> boxIndices = {
            0, 2, 3, 0, 3, 1,
            4, 5, 7, 4, 7, 6,
            0, 1, 5, 0, 5, 4,
            2, 6, 7, 2, 7, 3,
            0, 4, 6, 0, 6, 2,
            1, 3, 7, 1, 7, 5
        };

        AddTriangles(corners, boxIndices);
    }

    void NavTileInput::AddVolume(NavConvexVolume&& volume) {
        if (volume.points.size() < 3 || volume.maxY <= volume.minY) {
            SR_ERROR("NavTileInput::AddVolume() : volume needs at least 3 points and maxY above minY! Points: {}, min: {}, max: {}",
                volume.points.size(), volume.minY, volume.maxY
            );
            return;
        }

        m_volumes.emplace_back(std::move(volume));
    }

    void NavTileInput::AddVertex(const SR_MATH_NS::FVector3& vertex) {
        if (m_vertices.empty()) {
            m_bounds = SR_MATH_NS::AABB(vertex, vertex);
        }
        else {
            m_bounds.min = m_bounds.min.Min(vertex);
            m_bounds.max = m_bounds.max.Max(vertex);
        }

        m_vertices.push_back(vertex);
    }
}

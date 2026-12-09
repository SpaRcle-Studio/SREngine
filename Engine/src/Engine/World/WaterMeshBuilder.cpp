//
// Created by Monika on 09.12.2026.
//

#include <Engine/World/WaterMeshBuilder.h>

namespace SR_CORE_NS {
    static float_t WaterMeshAxisValue(const SR_MATH_NS::FVector3& vector, int32_t axis) {
        return axis == 0 ? vector.x : (axis == 1 ? vector.y : vector.z);
    }

    static SR_MATH_NS::FVector3 WaterMeshAxisVector(int32_t axis, float_t value) {
        SR_MATH_NS::FVector3 result(0.f);
        if (axis == 0) {
            result.x = value;
        }
        else if (axis == 1) {
            result.y = value;
        }
        else {
            result.z = value;
        }
        return result;
    }

    static SR_MATH_NS::IVector3 WaterMeshAxisOffset(int32_t axis, int32_t value) {
        SR_MATH_NS::IVector3 result(0);
        if (axis == 0) {
            result.x = value;
        }
        else if (axis == 1) {
            result.y = value;
        }
        else {
            result.z = value;
        }
        return result;
    }

    SR_MATH_NS::FVector3 WaterMeshBuilder::GetPointPosition(const SR_MATH_NS::IVector3& point) const {
        return SR_MATH_NS::FVector3(
            (static_cast<float_t>(point.x) - 0.5f) * m_settings.voxelSize.x,
            (static_cast<float_t>(point.y) - 0.5f) * m_settings.voxelSize.y,
            (static_cast<float_t>(point.z) - 0.5f) * m_settings.voxelSize.z
        );
    }

    float_t WaterMeshBuilder::GetHeight(const SR_MATH_NS::FVector3& position) const {
        if (m_settings.isSphere) {
            return (position - m_settings.sphereCenter).Length();
        }
        return position.y;
    }

    SR_MATH_NS::FVector3 WaterMeshBuilder::GetCornerAtLevel(const SR_MATH_NS::FVector3& base, float_t level) const {
        const double_t limit = static_cast<double_t>(WaterMeshAxisValue(m_settings.voxelSize, m_axis)) * 4.0;
        double_t distance = 0.0;

        if (m_settings.isSphere) {
            /// |base - center + axis * t| = level; на радиусе планеты float теряет миллиметры
            const double_t cx = static_cast<double_t>(base.x) - static_cast<double_t>(m_settings.sphereCenter.x);
            const double_t cy = static_cast<double_t>(base.y) - static_cast<double_t>(m_settings.sphereCenter.y);
            const double_t cz = static_cast<double_t>(base.z) - static_cast<double_t>(m_settings.sphereCenter.z);
            const double_t projection = cx * m_axisDirection.x + cy * m_axisDirection.y + cz * m_axisDirection.z;
            const double_t radius = static_cast<double_t>(level);
            const double_t discriminant = projection * projection - (cx * cx + cy * cy + cz * cz - radius * radius);
            if (discriminant < 0.0) {
                return base;
            }
            distance = -projection + std::sqrt(discriminant);
        }
        else {
            const double_t direction = WaterMeshAxisValue(m_axisDirection, 1);
            if (std::abs(direction) < 1e-6) {
                return base;
            }
            distance = (static_cast<double_t>(level) - static_cast<double_t>(base.y)) / direction;
        }

        if (std::abs(distance) > limit) {
            return base;
        }
        return base + m_axisDirection * static_cast<float_t>(distance);
    }

    bool WaterMeshBuilder::IsWater(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) const {
        return m_pCells && *m_pCells && (*m_pCells)(point, cell) && cell.fill >= m_settings.minFill;
    }

    bool WaterMeshBuilder::FindSurfaceLevel(const SR_MATH_NS::IVector3& point, float_t level, float_t& result) const {
        static constexpr std::array<int32_t, 3> layers = { 0, 1, -1 };

        for (auto&& layer : layers) {
            const SR_MATH_NS::IVector3 candidate = point + m_upOffset * layer;

            WaterMeshCell cell;
            WaterMeshCell above;
            if (!IsWater(candidate, cell) || IsWater(candidate + m_upOffset, above)) {
                continue;
            }

            const float_t surface = std::min(cell.level, GetHeight(GetPointPosition(candidate)) + m_halfVoxel);
            if (std::abs(surface - level) <= m_halfVoxel) {
                result = surface;
                return true;
            }
        }

        return false;
    }

    float_t WaterMeshBuilder::GetCornerLevel(const SR_MATH_NS::IVector3& point, const SR_MATH_NS::IVector3& offsetB, const SR_MATH_NS::IVector3& offsetC, float_t level) const {
        float_t sum = level;
        float_t count = 1.f;

        const std::array<SR_MATH_NS::IVector3, 3> columns = { point + offsetB, point + offsetC, point + offsetB + offsetC };
        for (auto&& column : columns) {
            float_t surface = 0.f;
            if (FindSurfaceLevel(column, level, surface)) {
                sum += surface;
                count += 1.f;
            }
        }

        return sum / count;
    }

    void WaterMeshBuilder::AddQuad(const SR_MATH_NS::IVector3& point, float_t level) {
        const SR_MATH_NS::FVector3 position = GetPointPosition(point);
        const int32_t axisB = (m_axis + 1) % 3;
        const int32_t axisC = (m_axis + 2) % 3;
        const SR_MATH_NS::FVector3 halfB = WaterMeshAxisVector(axisB, WaterMeshAxisValue(m_settings.voxelSize, axisB) * 0.5f);
        const SR_MATH_NS::FVector3 halfC = WaterMeshAxisVector(axisC, WaterMeshAxisValue(m_settings.voxelSize, axisC) * 0.5f);
        const SR_MATH_NS::IVector3 stepB = WaterMeshAxisOffset(axisB, 1);
        const SR_MATH_NS::IVector3 stepC = WaterMeshAxisOffset(axisC, 1);

        const uint32_t first = static_cast<uint32_t>(m_vertices.size());
        m_vertices.emplace_back(GetCornerAtLevel(position - halfB - halfC, GetCornerLevel(point, stepB * -1, stepC * -1, level)) - m_settings.origin);
        m_vertices.emplace_back(GetCornerAtLevel(position + halfB - halfC, GetCornerLevel(point, stepB, stepC * -1, level)) - m_settings.origin);
        m_vertices.emplace_back(GetCornerAtLevel(position + halfB + halfC, GetCornerLevel(point, stepB, stepC, level)) - m_settings.origin);
        m_vertices.emplace_back(GetCornerAtLevel(position - halfB + halfC, GetCornerLevel(point, stepB * -1, stepC, level)) - m_settings.origin);

        m_indices.emplace_back(first);
        m_indices.emplace_back(first + 1);
        m_indices.emplace_back(first + 2);
        m_indices.emplace_back(first);
        m_indices.emplace_back(first + 2);
        m_indices.emplace_back(first + 3);
    }

    void WaterMeshBuilder::Build(const Settings& settings, const CellFunction& cells) {
        SR_TRACY_ZONE;

        m_settings = settings;
        m_pCells = &cells;
        m_vertices.clear();
        m_indices.clear();
        m_surfacePoints.clear();
        m_surfaceLevels.clear();

        const int32_t size = std::max(m_settings.blockSize, 1);
        m_hasQuad.assign(static_cast<uint64_t>(size) * size * size, 0);

        const SR_MATH_NS::IVector3 origin = m_settings.blockCoord * size;
        const SR_MATH_NS::FVector3 center = GetPointPosition(origin + SR_MATH_NS::IVector3(size / 2));
        const SR_MATH_NS::FVector3 up = m_settings.isSphere ? (center - m_settings.sphereCenter).Normalized() : SR_MATH_NS::FVector3(0.f, 1.f, 0.f);

        m_axis = 0;
        for (int32_t i = 1; i < 3; ++i) {
            if (std::abs(WaterMeshAxisValue(up, i)) > std::abs(WaterMeshAxisValue(up, m_axis))) {
                m_axis = i;
            }
        }
        m_upSign = WaterMeshAxisValue(up, m_axis) > 0.f ? 1 : -1;
        m_axisDirection = WaterMeshAxisVector(m_axis, static_cast<float_t>(m_upSign));

        m_upOffset = WaterMeshAxisOffset(m_axis, m_upSign);
        m_halfVoxel = WaterMeshAxisValue(m_settings.voxelSize, m_axis) * 0.5f;

        const SR_MATH_NS::IVector3 upOffset = m_upOffset;
        const float_t halfVoxel = m_halfVoxel;

        auto&& isWater = [this](const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) {
            return IsWater(point, cell);
        };

        auto&& getLocalIndex = [size](const SR_MATH_NS::IVector3& local) {
            return (local.z * size + local.y) * size + local.x;
        };

        for (int32_t z = 0; z < size; ++z) {
            for (int32_t y = 0; y < size; ++y) {
                for (int32_t x = 0; x < size; ++x) {
                    const SR_MATH_NS::IVector3 local(x, y, z);
                    const SR_MATH_NS::IVector3 point = origin + local;

                    WaterMeshCell cell;
                    WaterMeshCell above;
                    if (!isWater(point, cell) || isWater(point + upOffset, above)) {
                        continue;
                    }

                    /// Давление поднимает уровень над клеткой, видимая поверхность - не выше её верха
                    const float_t level = std::min(cell.level, GetHeight(GetPointPosition(point)) + halfVoxel);

                    m_hasQuad[getLocalIndex(local)] = 1;
                    m_surfacePoints.emplace_back(point);
                    m_surfaceLevels.emplace_back(level);
                    AddQuad(point, level);
                }
            }
        }

        const std::array<SR_MATH_NS::IVector3, 4> sides = {
            WaterMeshAxisOffset((m_axis + 1) % 3, 1), WaterMeshAxisOffset((m_axis + 1) % 3, -1),
            WaterMeshAxisOffset((m_axis + 2) % 3, 1), WaterMeshAxisOffset((m_axis + 2) % 3, -1)
        };

        for (uint64_t i = 0; i < m_surfacePoints.size(); ++i) {
            for (auto&& side : sides) {
                const SR_MATH_NS::IVector3 point = m_surfacePoints[i] + side;
                const SR_MATH_NS::IVector3 local = point - origin;
                if (local.x < 0 || local.y < 0 || local.z < 0 || local.x >= size || local.y >= size || local.z >= size) {
                    continue;
                }

                const int32_t index = getLocalIndex(local);
                WaterMeshCell cell;
                WaterMeshCell above;
                if (m_hasQuad[index] != 0 || isWater(point, cell) || isWater(point + upOffset, above)) {
                    continue;
                }

                /// Продолжение - только к берегу: у воды в воздухе (падающей) оно висело бы рядом с ней
                WaterMeshCell below;
                const bool hasBelow = cells && cells(point - upOffset, below);
                if (cell.ground == 0 && (!hasBelow || below.ground < 128)) {
                    continue;
                }

                m_hasQuad[index] = 1;
                AddQuad(point, m_surfaceLevels[i]);
            }
        }

        m_pCells = nullptr;
    }
}

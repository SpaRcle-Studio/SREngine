//
// Created by Monika on 09.12.2026.
//

#include <Engine/World/WaterMeshBuilder.h>

namespace SR_CORE_NS {
    /// Клетка под водой заполнена водой и грунтом не меньше (из 255) - вода опирается на неё, иначе падает
    static constexpr int32_t WATER_MESH_SUPPORT = 230;
    /// Клетка с таким грунтом (из 255) - твёрдая: вода на ней лежит, грань струи к ней не видна
    static constexpr uint8_t WATER_MESH_SOLID_GROUND = 128;
    /// Перепад уровней соседних столбцов (в полувокселях), который сглаживается: вода, стекающая по склону уступами в
    /// клетку, рисуется скатом, а не ступенями
    static constexpr float_t WATER_MESH_SMOOTH_STEP = 2.5f;
    /// Клетка с водой и грунтом меньше этого (из 255) - воздух под струёй
    static constexpr int32_t WATER_MESH_AIR = 64;
    /// Заполненность (из 255), с которой падающая вода рисуется струёй
    static constexpr uint8_t WATER_MESH_MIN_STREAM_FILL = 3;
    /// Сторона сечения самой тонкой струи в долях клетки
    static constexpr float_t WATER_MESH_MIN_STREAM_WIDTH = 0.2f;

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
            if (!IsSurface(candidate, cell)) {
                continue;
            }

            const float_t surface = std::min(cell.level, GetHeight(GetPointPosition(candidate)) + m_halfVoxel);
            if (std::abs(surface - level) <= m_halfVoxel * WATER_MESH_SMOOTH_STEP) {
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

    bool WaterMeshBuilder::IsFalling(const SR_MATH_NS::IVector3& point) const {
        WaterMeshCell below;
        WaterMeshCell secondBelow;
        if (!m_pCells || !*m_pCells || !(*m_pCells)(point - m_upOffset, below) || !(*m_pCells)(point - m_upOffset * 2, secondBelow)) {
            return false;
        }

        /// Опора - вода с грунтом в клетке ниже. Грунт двумя клетками ниже - уступ склона в клетку: вода с него стекает
        /// слоем, а не падает
        const int32_t support = static_cast<int32_t>(below.fill) + static_cast<int32_t>(below.ground);
        return support < WATER_MESH_SUPPORT && secondBelow.ground < WATER_MESH_SOLID_GROUND;
    }

    bool WaterMeshBuilder::IsStream(const SR_MATH_NS::IVector3& point, const WaterMeshCell& cell) const {
        /// Тонкая струя видна и ниже порога поверхности: она занимает клетку лишь на тик
        if (cell.fill < WATER_MESH_MIN_STREAM_FILL) {
            return false;
        }

        /// Капля над водой (всплеск) - не струя: под ней вода, над ней ничего
        WaterMeshCell below;
        WaterMeshCell above;
        const bool hasAirBelow = (*m_pCells)(point - m_upOffset, below) &&
            static_cast<int32_t>(below.fill) + static_cast<int32_t>(below.ground) < WATER_MESH_AIR;
        const bool hasWaterAbove = (*m_pCells)(point + m_upOffset, above) && above.fill > 0;
        return hasAirBelow || hasWaterAbove;
    }

    bool WaterMeshBuilder::IsSurface(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) const {
        if (!IsWater(point, cell) || IsFalling(point)) {
            return false;
        }

        /// Струя, падающая в воду, не закрывает её поверхность
        WaterMeshCell above;
        return !IsWater(point + m_upOffset, above) || IsFalling(point + m_upOffset);
    }

    SR_MATH_NS::FVector3 WaterMeshBuilder::GetUp(const SR_MATH_NS::FVector3& position) const {
        if (m_settings.isSphere) {
            return (position - m_settings.sphereCenter).Normalized();
        }
        return SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
    }

    void WaterMeshBuilder::AddFace(const std::array<SR_MATH_NS::FVector3, 4>& corners, const SR_MATH_NS::FVector3& normal) {
        const uint32_t first = static_cast<uint32_t>(m_vertices.size());

        for (auto&& corner : corners) {
            m_vertices.emplace_back(corner - m_settings.origin);
            m_normals.emplace_back(normal);
        }

        m_indices.emplace_back(first);
        m_indices.emplace_back(first + 1);
        m_indices.emplace_back(first + 2);
        m_indices.emplace_back(first);
        m_indices.emplace_back(first + 2);
        m_indices.emplace_back(first + 3);
    }

    void WaterMeshBuilder::AddQuad(const SR_MATH_NS::IVector3& point, float_t level) {
        const SR_MATH_NS::FVector3 position = GetPointPosition(point);
        const int32_t axisB = (m_axis + 1) % 3;
        const int32_t axisC = (m_axis + 2) % 3;
        const SR_MATH_NS::FVector3 halfB = WaterMeshAxisVector(axisB, WaterMeshAxisValue(m_settings.voxelSize, axisB) * 0.5f);
        const SR_MATH_NS::FVector3 halfC = WaterMeshAxisVector(axisC, WaterMeshAxisValue(m_settings.voxelSize, axisC) * 0.5f);
        const SR_MATH_NS::IVector3 stepB = WaterMeshAxisOffset(axisB, 1);
        const SR_MATH_NS::IVector3 stepC = WaterMeshAxisOffset(axisC, 1);

        AddFace({
            GetCornerAtLevel(position - halfB - halfC, GetCornerLevel(point, stepB * -1, stepC * -1, level)),
            GetCornerAtLevel(position + halfB - halfC, GetCornerLevel(point, stepB, stepC * -1, level)),
            GetCornerAtLevel(position + halfB + halfC, GetCornerLevel(point, stepB, stepC, level)),
            GetCornerAtLevel(position - halfB + halfC, GetCornerLevel(point, stepB * -1, stepC, level))
        }, GetUp(position));
    }

    void WaterMeshBuilder::AddFallingColumn(const SR_MATH_NS::IVector3& point, const WaterMeshCell& cell) {
        const SR_MATH_NS::FVector3 position = GetPointPosition(point);
        const SR_MATH_NS::FVector3 up = GetUp(position);
        const int32_t axisB = (m_axis + 1) % 3;
        const int32_t axisC = (m_axis + 2) % 3;

        /// Сечение струи - доля объёма клетки: сторона - корень из неё
        const float_t width = std::clamp(std::sqrt(static_cast<float_t>(cell.fill) / 255.f), WATER_MESH_MIN_STREAM_WIDTH, 1.f);

        const std::array<int32_t, 4> axes = { axisB, axisB, axisC, axisC };
        const std::array<int32_t, 4> signs = { 1, -1, 1, -1 };
        std::array<float_t, 4> extents = { };
        std::array<bool, 4> isOpen = { };

        for (uint32_t side = 0; side < 4; ++side) {
            const float_t half = WaterMeshAxisValue(m_settings.voxelSize, axes[side]) * 0.5f;
            WaterMeshCell neighbour;
            const bool hasNeighbour = m_pCells && *m_pCells && (*m_pCells)(point + WaterMeshAxisOffset(axes[side], signs[side]), neighbour);
            const bool hasWater = hasNeighbour && neighbour.fill > 0;

            /// К воде рядом струя доходит до границы клетки: соседние струи сливаются в один поток
            extents[side] = hasWater ? half : half * width;
            isOpen[side] = !hasWater && !(hasNeighbour && neighbour.ground >= WATER_MESH_SOLID_GROUND);
        }

        const float_t height = GetHeight(position);
        float_t top = height + m_halfVoxel;
        float_t bottom = height - m_halfVoxel;

        /// Начало струи - не выше воды, которая в неё переливается: её уровень в клетке
        WaterMeshCell above;
        if (!(*m_pCells)(point + m_upOffset, above) || above.fill == 0) {
            top = std::clamp(cell.level, bottom + m_halfVoxel * 0.4f, top);
        }

        /// Нижняя клетка струи уходит в воду под ней до её поверхности
        WaterMeshCell below;
        if (IsWater(point - m_upOffset, below) && !IsFalling(point - m_upOffset)) {
            bottom = std::max(std::min(bottom, below.level), height - m_halfVoxel * 3.f);
        }

        auto&& getBase = [&](int32_t signB, int32_t signC) {
            const float_t extentB = signB > 0 ? extents[0] : -extents[1];
            const float_t extentC = signC > 0 ? extents[2] : -extents[3];
            return position + WaterMeshAxisVector(axisB, extentB) + WaterMeshAxisVector(axisC, extentC);
        };

        /// Углы грани каждой стороны: знаки по осям B и C
        const std::array<std::array<int32_t, 4>, 4> faces = { {
            { 1, -1, 1, 1 },
            { -1, -1, -1, 1 },
            { -1, 1, 1, 1 },
            { -1, -1, 1, -1 }
        } };

        for (uint32_t side = 0; side < 4; ++side) {
            if (!isOpen[side]) {
                continue;
            }

            /// Нормаль грани - поперёк "вверх", а не по оси сетки: ось бывает наклонена к нему
            SR_MATH_NS::FVector3 normal = WaterMeshAxisVector(axes[side], static_cast<float_t>(signs[side]));
            normal = (normal - up * normal.Dot(up)).Normalized();

            const SR_MATH_NS::FVector3 first = getBase(faces[side][0], faces[side][1]);
            const SR_MATH_NS::FVector3 second = getBase(faces[side][2], faces[side][3]);

            AddFace({
                GetCornerAtLevel(first, bottom),
                GetCornerAtLevel(second, bottom),
                GetCornerAtLevel(second, top),
                GetCornerAtLevel(first, top)
            }, normal);
        }
    }

    void WaterMeshBuilder::Build(const Settings& settings, const CellFunction& cells) {
        SR_TRACY_ZONE;

        m_settings = settings;
        m_pCells = &cells;
        m_vertices.clear();
        m_normals.clear();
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
                    if (cells && cells(point, cell) && cell.fill > 0 && IsFalling(point)) {
                        if (IsStream(point, cell)) {
                            AddFallingColumn(point, cell);
                        }
                        continue;
                    }

                    if (!IsSurface(point, cell)) {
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

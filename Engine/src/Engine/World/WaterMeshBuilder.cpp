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
    /// Слоёв вверх и вниз от слоя угла, в которых ищется поверхность соседнего столбца: при наклоне сетки она бывает в
    /// соседнем слое
    static constexpr int32_t WATER_MESH_SURFACE_SEARCH = 4;
    /// Угол прошлого меша на том же ребре с уровнем ближе этого (в полувокселях) - прежнее положение угла
    static constexpr float_t WATER_MESH_PREVIOUS_MATCH = 4.f;

    static SR_MATH_NS::IVector3 WaterMeshAxisOffset(int32_t axis, int32_t value) {
        SR_MATH_NS::IVector3 result(0);
        result.coord[axis] = value;
        return result;
    }

    static uint64_t WaterMeshEdgeKey(int32_t edgeB, int32_t edgeC) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(edgeB)) << 32) | static_cast<uint64_t>(static_cast<uint32_t>(edgeC));
    }

    WaterMeshBuilder::Position WaterMeshBuilder::GetPointPosition(const SR_MATH_NS::IVector3& point) const {
        return Position(
            (static_cast<double_t>(point.x) - 0.5) * static_cast<double_t>(m_settings.voxelSize.x),
            (static_cast<double_t>(point.y) - 0.5) * static_cast<double_t>(m_settings.voxelSize.y),
            (static_cast<double_t>(point.z) - 0.5) * static_cast<double_t>(m_settings.voxelSize.z)
        );
    }

    double_t WaterMeshBuilder::GetHeight(const Position& position) const {
        if (m_settings.isSphere) {
            const double_t x = position.x - m_center.x;
            const double_t y = position.y - m_center.y;
            const double_t z = position.z - m_center.z;
            return std::sqrt(x * x + y * y + z * z);
        }
        return position.y;
    }

    SR_MATH_NS::FVector3 WaterMeshBuilder::GetUp(const Position& position) const {
        if (m_settings.isSphere) {
            return SR_MATH_NS::FVector3(position.x - m_center.x, position.y - m_center.y, position.z - m_center.z).Normalized();
        }
        return SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
    }

    SR_MATH_NS::FVector3 WaterMeshBuilder::GetPointAtLevel(const Position& base, float_t level) const {
        const double_t limit = static_cast<double_t>(m_settings.voxelSize.coord[m_axis]) * 4.0;
        double_t distance = 0.0;

        if (m_settings.isSphere) {
            /// |base - center + axis * t| = level
            const double_t cx = base.x - m_center.x;
            const double_t cy = base.y - m_center.y;
            const double_t cz = base.z - m_center.z;
            const double_t projection = (base.coord[m_axis] - m_center.coord[m_axis]) * static_cast<double_t>(m_upSign);
            const double_t radius = static_cast<double_t>(level);
            const double_t discriminant = projection * projection - (cx * cx + cy * cy + cz * cz - radius * radius);
            if (discriminant >= 0.0) {
                distance = -projection + std::sqrt(discriminant);
            }
        }
        else if (m_axis == 1) {
            distance = (static_cast<double_t>(level) - base.y) * static_cast<double_t>(m_upSign);
        }

        if (std::abs(distance) > limit) {
            distance = 0.0;
        }

        Position result = base;
        result.coord[m_axis] += distance * static_cast<double_t>(m_upSign);
        return SR_MATH_NS::FVector3(result.x - m_origin.x, result.y - m_origin.y, result.z - m_origin.z);
    }

    SR_MATH_NS::FVector3 WaterMeshBuilder::GetEdgePoint(int32_t edgeB, int32_t edgeC, float_t level, const SR_MATH_NS::IVector3& layerPoint) const {
        const int32_t axisB = (m_axis + 1) % 3;
        const int32_t axisC = (m_axis + 2) % 3;

        /// Ребро со стороны +B точки p лежит на p * voxel: клетка точки - [(p - 1) * voxel, p * voxel]
        Position position = GetPointPosition(layerPoint);
        position.coord[axisB] = static_cast<double_t>(edgeB) * static_cast<double_t>(m_settings.voxelSize.coord[axisB]);
        position.coord[axisC] = static_cast<double_t>(edgeC) * static_cast<double_t>(m_settings.voxelSize.coord[axisC]);

        const double_t layer = position.coord[m_axis];
        double_t value = layer;

        if (m_settings.isSphere) {
            const double_t b = position.coord[axisB] - m_center.coord[axisB];
            const double_t c = position.coord[axisC] - m_center.coord[axisC];
            const double_t radius = static_cast<double_t>(level);
            const double_t square = radius * radius - b * b - c * c;
            if (square >= 0.0) {
                value = m_center.coord[m_axis] + static_cast<double_t>(m_upSign) * std::sqrt(square);
            }
        }
        else if (m_axis == 1) {
            value = static_cast<double_t>(level);
        }

        if (std::abs(value - layer) > static_cast<double_t>(m_settings.voxelSize.coord[m_axis]) * 4.0) {
            value = layer;
        }

        position.coord[m_axis] = value;
        return SR_MATH_NS::FVector3(position.x - m_origin.x, position.y - m_origin.y, position.z - m_origin.z);
    }

    bool WaterMeshBuilder::IsWater(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) const {
        return m_pCells && *m_pCells && (*m_pCells)(point, cell) && cell.fill >= m_settings.minFill;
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

    void WaterMeshBuilder::CollectColumnSurfaces() {
        const int32_t size = m_settings.blockSize;
        const int32_t side = size + 2;
        const int32_t axisB = (m_axis + 1) % 3;
        const int32_t axisC = (m_axis + 2) % 3;

        m_columnSurfaces.clear();
        m_columnStarts.clear();
        m_columnStarts.reserve(static_cast<uint64_t>(side) * side + 1);

        for (int32_t c = -1; c <= size; ++c) {
            for (int32_t b = -1; b <= size; ++b) {
                m_columnStarts.emplace_back(static_cast<uint32_t>(m_columnSurfaces.size()));

                for (int32_t layer = -WATER_MESH_SURFACE_SEARCH; layer < size + WATER_MESH_SURFACE_SEARCH; ++layer) {
                    SR_MATH_NS::IVector3 point = m_blockOrigin;
                    point.coord[axisB] += b;
                    point.coord[axisC] += c;
                    point.coord[m_axis] += layer;

                    WaterMeshCell cell;
                    if (!IsSurface(point, cell)) {
                        continue;
                    }

                    /// Давление поднимает уровень над клеткой, видимая поверхность - не выше её верха
                    const float_t top = static_cast<float_t>(GetHeight(GetPointPosition(point))) + m_halfVoxel;
                    m_columnSurfaces.emplace_back(ColumnSurface { layer, std::min(cell.level, top), cell.flow });
                }
            }
        }

        m_columnStarts.emplace_back(static_cast<uint32_t>(m_columnSurfaces.size()));
    }

    bool WaterMeshBuilder::FindSurface(const SR_MATH_NS::IVector3& point, float_t reference, float_t& level, SR_MATH_NS::FVector3& flow) const {
        const int32_t size = m_settings.blockSize;
        const SR_MATH_NS::IVector3 local = point - m_blockOrigin;
        const int32_t b = local.coord[(m_axis + 1) % 3];
        const int32_t c = local.coord[(m_axis + 2) % 3];
        if (b < -1 || c < -1 || b > size || c > size) {
            return false;
        }

        const uint64_t column = static_cast<uint64_t>(c + 1) * static_cast<uint64_t>(size + 2) + static_cast<uint64_t>(b + 1);
        const int32_t layer = local.coord[m_axis];

        bool isFound = false;
        float_t best = 0.f;

        for (uint32_t i = m_columnStarts[column]; i < m_columnStarts[column + 1]; ++i) {
            auto&& surface = m_columnSurfaces[i];
            if (std::abs(surface.layer - layer) > WATER_MESH_SURFACE_SEARCH) {
                continue;
            }

            const float_t distance = std::abs(surface.level - reference);
            if (!isFound || distance < best) {
                isFound = true;
                best = distance;
                level = surface.level;
                flow = surface.flow;
            }
        }

        return isFound;
    }

    void WaterMeshBuilder::FindPrevious(Corner& corner, uint64_t edge, float_t level) const {
        corner.previousPosition = corner.position;
        corner.previousFlow = corner.flow;

        if (!m_pPrevious || m_pPrevious->empty()) {
            return;
        }

        auto&& previous = *m_pPrevious;
        auto pIt = std::lower_bound(previous.begin(), previous.end(), edge, [](const WaterMeshCorner& item, uint64_t key) {
            return item.edge < key;
        });

        const WaterMeshCorner* pBest = nullptr;
        float_t best = m_halfVoxel * WATER_MESH_PREVIOUS_MATCH;

        for (; pIt != previous.end() && pIt->edge == edge; ++pIt) {
            const float_t distance = std::abs(pIt->level - level);
            if (distance <= best) {
                best = distance;
                pBest = &*pIt;
            }
        }

        if (pBest) {
            corner.previousPosition = pBest->position;
            corner.previousFlow = pBest->flow;
        }
    }

    WaterMeshBuilder::Corner WaterMeshBuilder::GetCorner(const SR_MATH_NS::IVector3& point, int32_t signB, int32_t signC, float_t reference) {
        const int32_t axisB = (m_axis + 1) % 3;
        const int32_t axisC = (m_axis + 2) % 3;
        const int32_t edgeB = point.coord[axisB] + (signB > 0 ? 0 : -1);
        const int32_t edgeC = point.coord[axisC] + (signC > 0 ? 0 : -1);

        /// Поверхности четырёх столбцов вокруг ребра по возрастанию уровня
        std::array<float_t, 4> levels = { };
        std::array<SR_MATH_NS::FVector3, 4> flows = { };
        uint32_t count = 0;

        for (int32_t j = 0; j < 2; ++j) {
            for (int32_t i = 0; i < 2; ++i) {
                SR_MATH_NS::IVector3 column = point;
                column.coord[axisB] = edgeB + i;
                column.coord[axisC] = edgeC + j;

                float_t level = 0.f;
                SR_MATH_NS::FVector3 flow;
                if (!FindSurface(column, reference, level, flow)) {
                    continue;
                }

                uint32_t k = count;
                while (k > 0 && levels[k - 1] > level) {
                    levels[k] = levels[k - 1];
                    flows[k] = flows[k - 1];
                    --k;
                }
                levels[k] = level;
                flows[k] = flow;
                ++count;
            }
        }

        /// Уровень угла - среднее по цепочке уровней с перепадами не больше порога, в которую входит ближайший к уровню
        /// четырёхугольника. Цепочка одна для всех четырёхугольников с уровнями в ней: их углы совпадают точно
        const float_t tolerance = m_halfVoxel * WATER_MESH_SMOOTH_STEP;
        float_t level = reference;
        SR_MATH_NS::FVector3 flow;

        uint32_t nearest = 0;
        for (uint32_t k = 1; k < count; ++k) {
            if (std::abs(levels[k] - reference) < std::abs(levels[nearest] - reference)) {
                nearest = k;
            }
        }

        if (count > 0 && std::abs(levels[nearest] - reference) <= tolerance) {
            uint32_t first = nearest;
            while (first > 0 && levels[first] - levels[first - 1] <= tolerance) {
                --first;
            }

            uint32_t last = nearest;
            while (last + 1 < count && levels[last + 1] - levels[last] <= tolerance) {
                ++last;
            }

            float_t sum = 0.f;
            for (uint32_t k = first; k <= last; ++k) {
                sum += levels[k];
                flow += flows[k];
            }

            const float_t members = static_cast<float_t>(last - first + 1);
            level = sum / members;
            flow = flow / members;
        }

        Corner corner;
        corner.position = GetEdgePoint(edgeB, edgeC, level, point);
        corner.flow = flow;

        const uint64_t edge = WaterMeshEdgeKey(edgeB, edgeC);
        FindPrevious(corner, edge, level);
        m_corners.emplace_back(WaterMeshCorner { edge, level, corner.position, corner.flow });

        return corner;
    }

    void WaterMeshBuilder::AddFace(const std::array<Corner, 4>& corners, const SR_MATH_NS::FVector3& normal) {
        const uint32_t first = static_cast<uint32_t>(m_vertices.size());

        for (auto&& corner : corners) {
            m_vertices.emplace_back(corner.position);
            m_previousVertices.emplace_back(corner.previousPosition);
            m_normals.emplace_back(normal);
            m_flows.emplace_back(corner.flow);
            m_previousFlows.emplace_back(corner.previousFlow);
        }

        m_indices.emplace_back(first);
        m_indices.emplace_back(first + 1);
        m_indices.emplace_back(first + 2);
        m_indices.emplace_back(first);
        m_indices.emplace_back(first + 2);
        m_indices.emplace_back(first + 3);
    }

    void WaterMeshBuilder::AddQuad(const SR_MATH_NS::IVector3& point, float_t level) {
        AddFace({
            GetCorner(point, -1, -1, level),
            GetCorner(point, 1, -1, level),
            GetCorner(point, 1, 1, level),
            GetCorner(point, -1, 1, level)
        }, GetUp(GetPointPosition(point)));
    }

    void WaterMeshBuilder::AddFallingColumn(const SR_MATH_NS::IVector3& point, const WaterMeshCell& cell) {
        const Position position = GetPointPosition(point);
        const SR_MATH_NS::FVector3 up = GetUp(position);
        const int32_t axisB = (m_axis + 1) % 3;
        const int32_t axisC = (m_axis + 2) % 3;

        /// Сечение струи - доля объёма клетки: сторона - корень из неё
        const float_t width = std::clamp(std::sqrt(static_cast<float_t>(cell.fill) / 255.f), WATER_MESH_MIN_STREAM_WIDTH, 1.f);

        const std::array<int32_t, 4> axes = { axisB, axisB, axisC, axisC };
        const std::array<int32_t, 4> signs = { 1, -1, 1, -1 };
        std::array<double_t, 4> extents = { };
        std::array<bool, 4> isOpen = { };

        for (uint32_t side = 0; side < 4; ++side) {
            const double_t half = static_cast<double_t>(m_settings.voxelSize.coord[axes[side]]) * 0.5;
            WaterMeshCell neighbour;
            const bool hasNeighbour = m_pCells && *m_pCells && (*m_pCells)(point + WaterMeshAxisOffset(axes[side], signs[side]), neighbour);
            const bool hasWater = hasNeighbour && neighbour.fill > 0;

            /// К воде рядом струя доходит до границы клетки: соседние струи сливаются в один поток
            extents[side] = hasWater ? half : half * static_cast<double_t>(width);
            isOpen[side] = !hasWater && !(hasNeighbour && neighbour.ground >= WATER_MESH_SOLID_GROUND);
        }

        const float_t height = static_cast<float_t>(GetHeight(position));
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
            Position base = position;
            base.coord[axisB] += signB > 0 ? extents[0] : -extents[1];
            base.coord[axisC] += signC > 0 ? extents[2] : -extents[3];
            return base;
        };

        auto&& makeCorner = [&](const Position& base, float_t level) {
            Corner corner;
            corner.position = GetPointAtLevel(base, level);
            corner.previousPosition = corner.position;
            return corner;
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
            SR_MATH_NS::FVector3 normal = WaterMeshAxisOffset(axes[side], signs[side]).Cast<float_t>();
            normal = (normal - up * normal.Dot(up)).Normalized();

            const Position first = getBase(faces[side][0], faces[side][1]);
            const Position second = getBase(faces[side][2], faces[side][3]);

            AddFace({
                makeCorner(first, bottom),
                makeCorner(second, bottom),
                makeCorner(second, top),
                makeCorner(first, top)
            }, normal);
        }
    }

    void WaterMeshBuilder::Build(const Settings& settings, const CellFunction& cells, const SR_UTILS_NS::Vector<WaterMeshCorner>& previous) {
        SR_TRACY_ZONE;

        m_settings = settings;
        m_pCells = &cells;
        m_pPrevious = &previous;
        m_vertices.clear();
        m_previousVertices.clear();
        m_normals.clear();
        m_flows.clear();
        m_previousFlows.clear();
        m_indices.clear();
        m_corners.clear();
        m_surfacePoints.clear();
        m_surfaceLevels.clear();

        const int32_t size = std::max(m_settings.blockSize, 1);
        m_settings.blockSize = size;
        m_hasQuad.assign(static_cast<uint64_t>(size) * size * size, 0);

        m_origin = Position(static_cast<double_t>(m_settings.origin.x), static_cast<double_t>(m_settings.origin.y), static_cast<double_t>(m_settings.origin.z));
        m_center = Position(static_cast<double_t>(m_settings.sphereCenter.x), static_cast<double_t>(m_settings.sphereCenter.y), static_cast<double_t>(m_settings.sphereCenter.z));
        m_blockOrigin = m_settings.blockCoord * size;

        const SR_MATH_NS::FVector3 up = GetUp(GetPointPosition(m_blockOrigin + SR_MATH_NS::IVector3(size / 2)));

        m_axis = 0;
        for (int32_t i = 1; i < 3; ++i) {
            if (std::abs(up.coord[i]) > std::abs(up.coord[m_axis])) {
                m_axis = i;
            }
        }
        m_upSign = up.coord[m_axis] > 0.f ? 1 : -1;
        m_upOffset = WaterMeshAxisOffset(m_axis, m_upSign);
        m_halfVoxel = m_settings.voxelSize.coord[m_axis] * 0.5f;

        CollectColumnSurfaces();

        auto&& getLocalIndex = [size](const SR_MATH_NS::IVector3& local) {
            return (local.z * size + local.y) * size + local.x;
        };

        for (int32_t z = 0; z < size; ++z) {
            for (int32_t y = 0; y < size; ++y) {
                for (int32_t x = 0; x < size; ++x) {
                    const SR_MATH_NS::IVector3 local(x, y, z);
                    const SR_MATH_NS::IVector3 point = m_blockOrigin + local;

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
                    const float_t level = std::min(cell.level, static_cast<float_t>(GetHeight(GetPointPosition(point))) + m_halfVoxel);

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
                const SR_MATH_NS::IVector3 local = point - m_blockOrigin;
                if (local.x < 0 || local.y < 0 || local.z < 0 || local.x >= size || local.y >= size || local.z >= size) {
                    continue;
                }

                const int32_t index = getLocalIndex(local);
                WaterMeshCell cell;
                WaterMeshCell above;
                if (m_hasQuad[index] != 0 || IsWater(point, cell) || IsWater(point + m_upOffset, above)) {
                    continue;
                }

                /// Продолжение - только к берегу: у воды в воздухе (падающей) оно висело бы рядом с ней
                WaterMeshCell below;
                const bool hasBelow = cells && cells(point - m_upOffset, below);
                if (cell.ground == 0 && (!hasBelow || below.ground < WATER_MESH_SOLID_GROUND)) {
                    continue;
                }

                m_hasQuad[index] = 1;
                AddQuad(point, m_surfaceLevels[i]);
            }
        }

        std::sort(m_corners.begin(), m_corners.end(), [](const WaterMeshCorner& left, const WaterMeshCorner& right) {
            if (left.edge != right.edge) {
                return left.edge < right.edge;
            }
            return left.level < right.level;
        });

        auto&& pEnd = std::unique(m_corners.begin(), m_corners.end(), [](const WaterMeshCorner& left, const WaterMeshCorner& right) {
            return left.edge == right.edge && SR_EQUALS(left.level, right.level);
        });
        m_corners.erase(pEnd, m_corners.end());

        m_pCells = nullptr;
        m_pPrevious = nullptr;
    }
}

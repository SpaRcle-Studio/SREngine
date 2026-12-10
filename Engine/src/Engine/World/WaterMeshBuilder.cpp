//
// Created by Monika on 09.12.2026.
//

#include <Engine/World/WaterMeshBuilder.h>

namespace SR_CORE_NS {
    /// Клетка под водой заполнена водой и грунтом не меньше (из 255) - вода опирается на неё, иначе падает
    static constexpr int32_t WATER_MESH_SUPPORT = 230;
    /// Клетка с таким грунтом (из 255) - твёрдая: вода на ней лежит, выше неё - потолок столба
    static constexpr uint8_t WATER_MESH_SOLID_GROUND = 128;
    /// Перепад уровней соседних столбцов (в полувокселях), который сглаживается: вода, стекающая по склону уступами в
    /// клетку, рисуется скатом, а не ступенями
    static constexpr float_t WATER_MESH_SMOOTH_STEP = 2.5f;
    /// Заполненность (из 255) падающей воды, удар которой даёт брызги
    static constexpr uint8_t WATER_MESH_MIN_STREAM_FILL = 3;
    /// Столб воды под струёй глубже этого (клеток) - водоём, в который она бьёт, даже если дна не видно
    static constexpr int32_t WATER_MESH_POOL_DEPTH = 8;
    /// Слоёв вверх и вниз от слоя угла, в которых ищется поверхность соседнего столбца: склон горба воды соединяет
    /// поверхности, далёкие по высоте
    static constexpr int32_t WATER_MESH_SURFACE_SEARCH = 12;
    /// Слоёв столба ниже области поиска: осевший уровень считается от грунта, а не от нижнего края блока, иначе у
    /// соседних по вертикали блоков он разошёлся бы
    static constexpr int32_t WATER_MESH_COLUMN_DEPTH = 16;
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

    SR_MATH_NS::IVector3 WaterMeshBuilder::GetColumnPoint(int32_t b, int32_t c, int32_t layer) const {
        SR_MATH_NS::IVector3 point = m_blockOrigin;
        point.coord[(m_axis + 1) % 3] += b;
        point.coord[(m_axis + 2) % 3] += c;
        point.coord[m_axis] += layer;
        return point;
    }

    SR_MATH_NS::FVector3 WaterMeshBuilder::GetPointAtLevel(const Position& base, float_t level) const {
        const double_t limit = static_cast<double_t>(m_settings.voxelSize.coord[m_axis]) * WATER_MESH_SURFACE_SEARCH;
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

        if (std::abs(value - layer) > static_cast<double_t>(m_settings.voxelSize.coord[m_axis]) * WATER_MESH_SURFACE_SEARCH) {
            value = layer;
        }

        position.coord[m_axis] = value;
        return SR_MATH_NS::FVector3(position.x - m_origin.x, position.y - m_origin.y, position.z - m_origin.z);
    }

    bool WaterMeshBuilder::IsWater(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) const {
        return m_pCells && *m_pCells && (*m_pCells)(point, cell) && cell.fill >= m_settings.minFill;
    }

    bool WaterMeshBuilder::IsFalling(const SR_MATH_NS::IVector3& point) const {
        WaterMeshCell cell;
        WaterMeshCell below;
        WaterMeshCell secondBelow;
        if (!m_pCells || !*m_pCells || !(*m_pCells)(point, cell) || !(*m_pCells)(point - m_upOffset, below) || !(*m_pCells)(point - m_upOffset * 2, secondBelow)) {
            return false;
        }

        /// Клетки наклонной сетки перекрываются по "вверх": в покое неполными бывают две клетки столба с одним уровнем
        if (below.fill > 0 && cell.level <= below.level + m_halfVoxel) {
            return false;
        }

        /// Опора - вода с грунтом в клетке ниже. Грунт двумя клетками ниже - уступ склона в клетку: вода с него стекает
        /// слоем, а не падает
        const int32_t support = static_cast<int32_t>(below.fill) + static_cast<int32_t>(below.ground);
        return support < WATER_MESH_SUPPORT && secondBelow.ground < WATER_MESH_SOLID_GROUND;
    }

    bool WaterMeshBuilder::IsResting(const SR_MATH_NS::IVector3& point) const {
        if (IsFalling(point)) {
            return false;
        }

        /// Опора - столб воды до грунта: полные клетки над воздухом - падающая порция, а не водоём. Незагруженная клетка -
        /// опора, как и в IsFalling
        for (int32_t depth = 1; depth <= WATER_MESH_POOL_DEPTH; ++depth) {
            WaterMeshCell cell;
            if (!(*m_pCells)(point - m_upOffset * depth, cell)) {
                return true;
            }
            if (cell.ground >= WATER_MESH_SOLID_GROUND) {
                return true;
            }
            if (static_cast<int32_t>(cell.fill) + static_cast<int32_t>(cell.ground) < WATER_MESH_SUPPORT) {
                WaterMeshCell under;
                return !(*m_pCells)(point - m_upOffset * (depth + 1), under) || under.ground >= WATER_MESH_SOLID_GROUND;
            }
        }

        return true;
    }

    void WaterMeshBuilder::CollectSplashes() {
        const int32_t size = m_settings.blockSize;

        for (int32_t z = 0; z < size; ++z) {
            for (int32_t y = 0; y < size; ++y) {
                for (int32_t x = 0; x < size; ++x) {
                    const SR_MATH_NS::IVector3 point = m_blockOrigin + SR_MATH_NS::IVector3(x, y, z);

                    WaterMeshCell cell;
                    if (!(*m_pCells)(point, cell) || cell.fill < WATER_MESH_MIN_STREAM_FILL || !IsFalling(point) || !IsResting(point - m_upOffset)) {
                        continue;
                    }

                    /// Вода бьёт в поверхность воды под собой, а над грунтом - в низ своей клетки
                    const Position position = GetPointPosition(point);
                    float_t level = static_cast<float_t>(GetHeight(position)) - m_halfVoxel;
                    WaterMeshCell below;
                    if (IsWater(point - m_upOffset, below)) {
                        level = below.level;
                    }

                    WaterMeshSplash splash;
                    splash.position = GetPointAtLevel(position, level);
                    splash.strength = static_cast<float_t>(cell.fill) / 255.f;
                    m_splashes.emplace_back(splash);
                }
            }
        }
    }

    void WaterMeshBuilder::CollectColumnSurfaces() {
        const int32_t size = m_settings.blockSize;
        const int32_t side = size + 2;
        const float_t voxelHeight = m_halfVoxel * 2.f;
        const float_t minWater = static_cast<float_t>(m_settings.minFill) / 255.f;

        /// Слои столбца снизу вверх по "вверх": от WATER_MESH_COLUMN_DEPTH под областью поиска до её верха
        const int32_t count = size + 2 * WATER_MESH_SURFACE_SEARCH + WATER_MESH_COLUMN_DEPTH;
        const int32_t firstLayer = m_upSign > 0
            ? -WATER_MESH_SURFACE_SEARCH - WATER_MESH_COLUMN_DEPTH
            : size - 1 + WATER_MESH_SURFACE_SEARCH + WATER_MESH_COLUMN_DEPTH;

        m_columnSurfaces.clear();
        m_columnStarts.clear();
        m_columnStarts.reserve(static_cast<uint64_t>(side) * side + 1);

        for (int32_t c = -1; c <= size; ++c) {
            for (int32_t b = -1; b <= size; ++b) {
                m_columnStarts.emplace_back(static_cast<uint32_t>(m_columnSurfaces.size()));

                /// Отрезок столба между грунтом снизу и потолком. Вода клетки считается, пока все клетки под ней от низа
                /// отрезка полны водой и грунтом: вода над неполной клеткой падает (струя, поток с высоты) и не встаёт
                /// столбом от земли. Поверхность - в верхней учтённой клетке с грунтом или водой, уровень - как у
                /// симуляции: низ клетки по "вверх" + занятая доля вокселя. Сумма клеток вдоль оси сетки с ним
                /// расходится: у наклонной сетки клетка поднимает уровень меньше вокселя, а заполненность считается по
                /// "вверх", и меш вставал бы выше или ниже воды колец
                bool isOpen = false;
                bool hasSpace = false;
                bool wasSpace = false;
                bool isSupported = true;
                bool hasTop = false;
                int32_t startLayer = 0;
                int32_t topLayer = 0;
                float_t topLevel = 0.f;
                float_t groundLevel = 0.f;
                bool hasGround = false;
                float_t water = 0.f;
                SR_MATH_NS::FVector3 flow;

                auto&& close = [&]() {
                    isOpen = false;
                    if (!hasSpace) {
                        return;
                    }

                    ColumnSurface surface;
                    surface.isWater = water >= minWater;
                    surface.level = hasTop ? topLevel : groundLevel;
                    surface.bottom = surface.isWater && hasGround ? std::min(groundLevel, surface.level) : surface.level;
                    surface.flow = surface.isWater ? flow : SR_MATH_NS::FVector3(0.f);
                    surface.layer = hasTop ? topLayer : startLayer;

                    /// Клетка, через которую проходит уровень на оси столбца: по ней же шейдер колец решает, чей блок рисует
                    /// воду, и иначе у края блока осталась бы щель или двойная вода
                    const SR_MATH_NS::FVector3 crossing = GetPointAtLevel(GetPointPosition(GetColumnPoint(b, c, surface.layer)), surface.level);
                    const double_t axisCoord = static_cast<double_t>(crossing.coord[m_axis]) + m_origin.coord[m_axis];
                    const int32_t cellPoint = static_cast<int32_t>(std::floor(axisCoord / static_cast<double_t>(m_settings.voxelSize.coord[m_axis]))) + 1;
                    surface.layer = cellPoint - m_blockOrigin.coord[m_axis];

                    m_columnSurfaces.emplace_back(surface);
                };

                for (int32_t k = 0; k < count; ++k) {
                    const int32_t layer = firstLayer + k * m_upSign;
                    const SR_MATH_NS::IVector3 point = GetColumnPoint(b, c, layer);

                    WaterMeshCell cell;
                    if (!(*m_pCells)(point, cell)) {
                        if (isOpen) {
                            close();
                        }
                        wasSpace = false;
                        continue;
                    }

                    const bool isSolid = cell.ground >= WATER_MESH_SOLID_GROUND;

                    if (isOpen && isSolid && wasSpace) {
                        close();
                    }

                    if (!isOpen) {
                        isOpen = true;
                        hasSpace = false;
                        hasTop = false;
                        hasGround = false;
                        startLayer = layer;
                        topLevel = 0.f;
                        groundLevel = static_cast<float_t>(GetHeight(GetPointPosition(point))) - m_halfVoxel;
                        water = 0.f;
                        flow = SR_MATH_NS::FVector3(0.f);
                        isSupported = true;
                    }

                    const bool isCounted = isSupported;
                    if (isCounted) {
                        const float_t groundPart = static_cast<float_t>(cell.ground) / 255.f;
                        const float_t waterPart = static_cast<float_t>(cell.fill) / 255.f;
                        const float_t cellBottom = static_cast<float_t>(GetHeight(GetPointPosition(point))) - m_halfVoxel;

                        if (cell.ground > 0) {
                            hasGround = true;
                            groundLevel = cellBottom + groundPart * voxelHeight;
                        }
                        /// Клетки наклонной сетки перекрываются по "вверх": крупица воды в клетке выше не опускает уровень
                        const float_t level = cellBottom + std::min(groundPart + waterPart, 1.f) * voxelHeight;
                        if ((cell.ground > 0 || cell.fill > 0) && (!hasTop || level >= topLevel)) {
                            topLayer = layer;
                            topLevel = level;
                            hasTop = true;
                        }

                        water += waterPart;
                        if (cell.fill >= m_settings.minFill) {
                            flow = cell.flow;
                        }
                    }
                    isSupported = isCounted && static_cast<int32_t>(cell.ground) + static_cast<int32_t>(cell.fill) >= WATER_MESH_SUPPORT;

                    hasSpace = hasSpace || !isSolid;
                    wasSpace = !isSolid;
                }

                if (isOpen) {
                    close();
                }
            }
        }

        m_columnStarts.emplace_back(static_cast<uint32_t>(m_columnSurfaces.size()));
    }

    const WaterMeshBuilder::ColumnSurface* WaterMeshBuilder::GetColumnBegin(int32_t b, int32_t c) const {
        const uint64_t column = static_cast<uint64_t>(c + 1) * static_cast<uint64_t>(m_settings.blockSize + 2) + static_cast<uint64_t>(b + 1);
        return m_columnSurfaces.data() + m_columnStarts[column];
    }

    const WaterMeshBuilder::ColumnSurface* WaterMeshBuilder::GetColumnEnd(int32_t b, int32_t c) const {
        const uint64_t column = static_cast<uint64_t>(c + 1) * static_cast<uint64_t>(m_settings.blockSize + 2) + static_cast<uint64_t>(b + 1);
        return m_columnSurfaces.data() + m_columnStarts[column + 1];
    }

    const WaterMeshBuilder::ColumnSurface* WaterMeshBuilder::FindSurface(const SR_MATH_NS::IVector3& point, float_t reference) const {
        const int32_t size = m_settings.blockSize;
        const SR_MATH_NS::IVector3 local = point - m_blockOrigin;
        const int32_t b = local.coord[(m_axis + 1) % 3];
        const int32_t c = local.coord[(m_axis + 2) % 3];
        if (b < -1 || c < -1 || b > size || c > size) {
            return nullptr;
        }

        const int32_t layer = local.coord[m_axis];
        const ColumnSurface* pBest = nullptr;
        float_t best = 0.f;

        for (const ColumnSurface* pSurface = GetColumnBegin(b, c); pSurface != GetColumnEnd(b, c); ++pSurface) {
            if (std::abs(pSurface->layer - layer) > WATER_MESH_SURFACE_SEARCH) {
                continue;
            }

            const float_t distance = std::abs(pSurface->level - reference);
            if (!pBest || distance < best) {
                pBest = pSurface;
                best = distance;
            }
        }

        return pBest;
    }

    bool WaterMeshBuilder::IsConnected(const ColumnSurface& lower, const ColumnSurface& higher) const {
        /// Грунт выше воды - берег: вода к нему не тянется
        if (!higher.isWater) {
            return false;
        }

        /// Перепад в пределах шага - шум уровней; вода выше, сплошная вбок до уровня нижней (горб, а не уступ), - склон
        const float_t tolerance = m_halfVoxel * WATER_MESH_SMOOTH_STEP;
        return higher.level - lower.level <= tolerance || higher.bottom <= lower.level + tolerance;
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
        std::array<const ColumnSurface*, 4> surfaces = { };
        uint32_t count = 0;

        for (int32_t j = 0; j < 2; ++j) {
            for (int32_t i = 0; i < 2; ++i) {
                SR_MATH_NS::IVector3 column = point;
                column.coord[axisB] = edgeB + i;
                column.coord[axisC] = edgeC + j;

                const ColumnSurface* pSurface = FindSurface(column, reference);
                if (!pSurface) {
                    continue;
                }

                uint32_t k = count;
                while (k > 0 && surfaces[k - 1]->level > pSurface->level) {
                    surfaces[k] = surfaces[k - 1];
                    --k;
                }
                surfaces[k] = pSurface;
                ++count;
            }
        }

        /// Уровень угла - среднее по цепочке связанных поверхностей, в которую входит ближайшая к уровню
        /// четырёхугольника. Цепочка одна для всех четырёхугольников с уровнями в ней: их углы совпадают точно
        const float_t tolerance = m_halfVoxel * WATER_MESH_SMOOTH_STEP;
        float_t level = reference;
        SR_MATH_NS::FVector3 flow;

        uint32_t nearest = 0;
        for (uint32_t k = 1; k < count; ++k) {
            if (std::abs(surfaces[k]->level - reference) < std::abs(surfaces[nearest]->level - reference)) {
                nearest = k;
            }
        }

        if (count > 0 && std::abs(surfaces[nearest]->level - reference) <= tolerance) {
            uint32_t first = nearest;
            while (first > 0 && IsConnected(*surfaces[first - 1], *surfaces[first])) {
                --first;
            }

            uint32_t last = nearest;
            while (last + 1 < count && IsConnected(*surfaces[last], *surfaces[last + 1])) {
                ++last;
            }

            float_t sum = 0.f;
            for (uint32_t k = first; k <= last; ++k) {
                sum += surfaces[k]->level;
                flow += surfaces[k]->flow;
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
        m_splashes.clear();
        m_surfacePoints.clear();
        m_surfaceLevels.clear();

        if (!cells) {
            m_pCells = nullptr;
            m_pPrevious = nullptr;
            return;
        }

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

        for (int32_t c = 0; c < size; ++c) {
            for (int32_t b = 0; b < size; ++b) {
                for (const ColumnSurface* pSurface = GetColumnBegin(b, c); pSurface != GetColumnEnd(b, c); ++pSurface) {
                    if (!pSurface->isWater || pSurface->layer < 0 || pSurface->layer >= size) {
                        continue;
                    }

                    const SR_MATH_NS::IVector3 point = GetColumnPoint(b, c, pSurface->layer);
                    m_hasQuad[getLocalIndex(point - m_blockOrigin)] = 1;
                    m_surfacePoints.emplace_back(point);
                    m_surfaceLevels.emplace_back(pSurface->level);
                    AddQuad(point, pSurface->level);
                }
            }
        }

        /// Склон горба воды доходит до земли: сухой столбец под ним получает четырёхугольник на своём грунте. Решает сам
        /// сухой столбец по соседям, поэтому у границы блоков решение одно
        const float_t tolerance = m_halfVoxel * WATER_MESH_SMOOTH_STEP;
        const std::array<std::array<int32_t, 2>, 4> sides = { { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } } };

        for (int32_t c = 0; c < size; ++c) {
            for (int32_t b = 0; b < size; ++b) {
                for (const ColumnSurface* pGround = GetColumnBegin(b, c); pGround != GetColumnEnd(b, c); ++pGround) {
                    if (pGround->isWater || pGround->layer < 0 || pGround->layer >= size) {
                        continue;
                    }

                    const SR_MATH_NS::IVector3 point = GetColumnPoint(b, c, pGround->layer);
                    const int32_t index = getLocalIndex(point - m_blockOrigin);
                    if (m_hasQuad[index] != 0) {
                        continue;
                    }

                    bool isSlope = false;
                    for (auto&& offset : sides) {
                        const int32_t nb = b + offset[0];
                        const int32_t nc = c + offset[1];
                        for (const ColumnSurface* pWater = GetColumnBegin(nb, nc); pWater != GetColumnEnd(nb, nc) && !isSlope; ++pWater) {
                            isSlope = pWater->isWater && std::abs(pWater->layer - pGround->layer) <= WATER_MESH_SURFACE_SEARCH &&
                                pWater->level > pGround->level + tolerance && IsConnected(*pGround, *pWater);
                        }
                    }

                    if (isSlope) {
                        m_hasQuad[index] = 1;
                        AddQuad(point, pGround->level);
                    }
                }
            }
        }

        const std::array<SR_MATH_NS::IVector3, 4> neighbours = {
            WaterMeshAxisOffset((m_axis + 1) % 3, 1), WaterMeshAxisOffset((m_axis + 1) % 3, -1),
            WaterMeshAxisOffset((m_axis + 2) % 3, 1), WaterMeshAxisOffset((m_axis + 2) % 3, -1)
        };

        for (uint64_t i = 0; i < m_surfacePoints.size(); ++i) {
            for (auto&& side : neighbours) {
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

                /// Продолжение - только к берегу: у воды в воздухе оно висело бы рядом с ней
                WaterMeshCell below;
                const bool hasBelow = cells(point - m_upOffset, below);
                if (cell.ground == 0 && (!hasBelow || below.ground < WATER_MESH_SOLID_GROUND)) {
                    continue;
                }

                m_hasQuad[index] = 1;
                AddQuad(point, m_surfaceLevels[i]);
            }
        }

        CollectSplashes();

        std::sort(m_corners.begin(), m_corners.end(), [](const WaterMeshCorner& left, const WaterMeshCorner& right) {
            if (left.edge != right.edge) {
                return left.edge < right.edge;
            }
            return left.level < right.level;
        });

        /// Допуск SR_EQUALS относителен и на радиусе планеты - десятки сантиметров: разные углы ребра слились бы, и вершина
        /// без своего прежнего угла двигалась бы на каждой постройке
        auto&& pEnd = std::unique(m_corners.begin(), m_corners.end(), [](const WaterMeshCorner& left, const WaterMeshCorner& right) {
            return left.edge == right.edge && SR_EQUALS_T(left.level, right.level, 1e-4f);
        });
        m_corners.erase(pEnd, m_corners.end());

        m_pCells = nullptr;
        m_pPrevious = nullptr;
    }
}

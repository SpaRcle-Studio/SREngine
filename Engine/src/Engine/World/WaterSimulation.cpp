//
// Created by Monika on 09.12.2026.
//

#include <Engine/World/WaterSimulation.h>

namespace SR_CORE_NS {
    /// Клетка с меньшей ёмкостью - грунт: в неё не течёт
    static constexpr float_t WATER_SIMULATION_MIN_CAPACITY = 0.001f;
    /// Доля выравнивающей массы, уходящая через грань за тик, кроме падения в свободный объём. Потоки по шести граням
    /// считаются от одного состояния: при инерции a доля выше (2 + 2a) / 6 клетка с соседями раскачивается
    static constexpr float_t WATER_SIMULATION_SPREAD_RATE = 0.25f;
    /// Грань с перепадом высот центров больше этой доли вокселя ведёт вниз
    static constexpr float_t WATER_SIMULATION_DOWN_SLOPE = 0.25f;
    /// Разность потенциалов в долях вокселя, ниже которой вода не течёт: вниз и по остальным граням.
    /// Без порога тонкий слой растекался бы без конца, а равновесие дрожало бы от округления высот
    static constexpr float_t WATER_SIMULATION_MIN_DOWN_DIFFERENCE = 0.002f;
    static constexpr float_t WATER_SIMULATION_MIN_SPREAD_DIFFERENCE = 0.01f;
    /// Доля свободного объёма неполной клетки, которую поток с инерцией наполняет через одну грань: все шесть - не больше её
    static constexpr float_t WATER_SIMULATION_MOMENTUM_FREE_SHARE = 1.f / 6.f;
    /// Доля инерции у грани, по которой вода течёт против перепада
    static constexpr float_t WATER_SIMULATION_UNDRIVEN_INERTIA = 0.5f;
    /// Поток через грань не больше этого (в UNIT) - блок спокоен: меньше шага заполненности осевшего блока (1/255)
    static constexpr int32_t WATER_SIMULATION_CALM_FLOW = WaterSimulation::UNIT / 256;

    static const std::array<SR_MATH_NS::IVector3, 6> WATER_SIMULATION_DIRECTIONS = {
        SR_MATH_NS::IVector3(1, 0, 0), SR_MATH_NS::IVector3(-1, 0, 0),
        SR_MATH_NS::IVector3(0, 1, 0), SR_MATH_NS::IVector3(0, -1, 0),
        SR_MATH_NS::IVector3(0, 0, 1), SR_MATH_NS::IVector3(0, 0, -1)
    };

    static int32_t WaterSimulationFloorDiv(int32_t value, int32_t divisor) {
        return value >= 0 ? value / divisor : (value - divisor + 1) / divisor;
    }

    static void WaterSimulationRunJobs(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job,
        const SR_HTYPES_NS::Function<void(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job)>& parallel
    ) {
        if (parallel && count > 1) {
            parallel(count, job);
            return;
        }

        for (uint32_t i = 0; i < count; ++i) {
            job(i);
        }
    }

    void WaterSimulation::SetVoxelHeight(float_t voxelHeight) {
        m_voxelHeight = std::max(voxelHeight, 0.001f);
    }

    void WaterSimulation::SetCompressibility(float_t compressibility) {
        m_compressibility = std::max(compressibility, 0.0001f);
    }

    void WaterSimulation::SetInertia(float_t inertia) {
        m_inertia = std::clamp(inertia, 0.f, 0.95f);
    }

    WaterSimulation::Block& WaterSimulation::Activate(const SR_MATH_NS::IVector3& coord) {
        auto&& pBlock = m_blocks[coord];
        if (!pBlock) {
            pBlock = SR_UTILS_NS::RawPointerHolder<Block>(new Block());
            pBlock->coord = coord;
            pBlock->reservoirLevel.fill(NO_RESERVOIR);
        }
        pBlock->calmTicks = 0;
        pBlock->isChanged = true;

        WakeAround(coord);

        return *pBlock;
    }

    void WaterSimulation::WakeAround(const SR_MATH_NS::IVector3& coord) {
        if (Block* pBlock = FindBlock(coord)) {
            pBlock->isAllAwake = true;
        }

        for (auto&& direction : WATER_SIMULATION_DIRECTIONS) {
            if (Block* pNeighbour = FindBlock(coord + direction)) {
                pNeighbour->isAllAwake = true;
            }
        }
    }

    bool WaterSimulation::IsAwake(const Block& block, int32_t x, int32_t y, int32_t z) {
        if (block.changed[GetIndex(x, y, z)] != 0) {
            return true;
        }

        constexpr int32_t last = Block::SIZE - 1;

        for (int32_t direction = 0; direction < 6; ++direction) {
            const SR_MATH_NS::IVector3& offset = WATER_SIMULATION_DIRECTIONS[direction];
            SR_MATH_NS::IVector3 next(x + offset.x, y + offset.y, z + offset.z);

            const Block* pTarget = &block;
            if (next.x < 0 || next.x > last || next.y < 0 || next.y > last || next.z < 0 || next.z > last) {
                pTarget = block.tick.neighbours[direction];
                next = next - offset * Block::SIZE;
            }

            if (pTarget && pTarget->changed[GetIndex(next.x, next.y, next.z)] != 0) {
                return true;
            }
        }

        return false;
    }

    void WaterSimulation::Deactivate(const SR_MATH_NS::IVector3& coord) {
        m_blocks.erase(coord);
    }

    void WaterSimulation::Clear() {
        m_blocks.clear();
        m_order.clear();
        m_wakeRequests.clear();
        m_calmBlocks.clear();
        m_reservoirExchange.clear();
    }

    WaterSimulation::Block* WaterSimulation::FindBlock(const SR_MATH_NS::IVector3& coord) {
        auto&& pIt = m_blocks.find(coord);
        return pIt == m_blocks.end() ? nullptr : pIt->second.Get();
    }

    const WaterSimulation::Block* WaterSimulation::FindBlock(const SR_MATH_NS::IVector3& coord) const {
        auto&& pIt = m_blocks.find(coord);
        return pIt == m_blocks.end() ? nullptr : pIt->second.Get();
    }

    /// ------------------------------------------ потенциал ------------------------------------------

    float_t WaterSimulation::GetCellPotential(const Cell& cell) const {
        const float_t capacity = 1.f - cell.ground;
        const float_t halfVoxel = m_voxelHeight * 0.5f;

        if (capacity < WATER_SIMULATION_MIN_CAPACITY) {
            return halfVoxel + m_voxelHeight * cell.mass / m_compressibility;
        }
        if (cell.mass <= capacity) {
            return -halfVoxel + m_voxelHeight * (cell.ground + cell.mass);
        }
        return halfVoxel + m_voxelHeight * (cell.mass - capacity) / m_compressibility;
    }

    float_t WaterSimulation::GetPotential(const Block& block, int32_t index) const {
        const Cell cell { block.height[index], block.ground[index], static_cast<float_t>(block.mass[index]) / static_cast<float_t>(UNIT) };
        return cell.height + GetCellPotential(cell);
    }

    float_t WaterSimulation::GetFill(const Block& block, int32_t index) {
        const float_t mass = static_cast<float_t>(block.mass[index]) / static_cast<float_t>(UNIT);
        return std::clamp(std::min(mass, 1.f - block.ground[index]), 0.f, 1.f);
    }

    float_t WaterSimulation::GetMassForLevel(float_t height, float_t ground, float_t level) const {
        const float_t capacity = 1.f - ground;
        if (capacity < WATER_SIMULATION_MIN_CAPACITY) {
            return 0.f;
        }

        const float_t local = level - height;
        const float_t halfVoxel = m_voxelHeight * 0.5f;
        if (local <= halfVoxel) {
            return std::clamp((local + halfVoxel) / m_voxelHeight - ground, 0.f, capacity);
        }
        return capacity + m_compressibility * (local - halfVoxel) / m_voxelHeight;
    }

    int64_t WaterSimulation::GetTotalMass() const {
        int64_t total = 0;
        for (auto&& [coord, pBlock] : m_blocks) {
            for (int32_t index = 0; index < Block::VOLUME; ++index) {
                if (pBlock->reservoirLevel[index] <= NO_RESERVOIR * 0.5f) {
                    total += pBlock->mass[index];
                }
            }
        }
        return total;
    }

    /// ------------------------------------------ потоки ------------------------------------------

    float_t WaterSimulation::GetEqualizingFlow(const Cell& from, const Cell& to, float_t difference) const {
        if (from.mass <= 0.f) {
            return 0.f;
        }

        /// Высоты центров вычитаются отдельно: потенциалы на радиусе планеты теряют миллиметры
        const float_t heightDifference = from.height - to.height;

        auto&& getDifference = [&](float_t flow) -> float_t {
            const Cell giver { from.height, from.ground, from.mass - flow };
            const Cell taker { to.height, to.ground, to.mass + flow };
            return heightDifference + GetCellPotential(giver) - GetCellPotential(taker);
        };

        /// Разность потенциалов кусочно-линейна по перетоку: изломы там, где одна из клеток наполняется ровно до ёмкости
        std::array<float_t, 4> points = { 0.f, from.mass, from.mass - (1.f - from.ground), (1.f - to.ground) - to.mass };
        std::sort(points.begin(), points.end());

        float_t previous = 0.f;
        float_t previousDifference = difference;
        if (previousDifference <= 0.f) {
            return 0.f;
        }

        for (auto&& point : points) {
            if (point <= previous || point > from.mass) {
                continue;
            }

            const float_t current = getDifference(point);
            if (current <= 0.f) {
                return previous + (point - previous) * previousDifference / (previousDifference - current);
            }

            previous = point;
            previousDifference = current;
        }

        return from.mass;
    }

    void WaterSimulation::GetFlow(const Cell& from, const Cell& to, float_t fromPotential, float_t toPotential, float_t& falling, float_t& spreading) const {
        falling = 0.f;
        spreading = 0.f;

        if (from.mass <= 0.f || 1.f - to.ground < WATER_SIMULATION_MIN_CAPACITY) {
            return;
        }

        const float_t slope = (from.height - to.height) / m_voxelHeight;
        const bool isDown = slope > WATER_SIMULATION_DOWN_SLOPE;

        const float_t potentialDifference = (from.height - to.height) + fromPotential - toPotential;
        /// Порог растекания - для свободной поверхности: под давлением он копился бы вдоль канала в перепад уровней
        const bool isPressured = from.mass >= 1.f - from.ground && to.mass >= 1.f - to.ground;
        const bool isSpreadThreshold = !isDown && !isPressured;
        const float_t minDifference = (isSpreadThreshold ? WATER_SIMULATION_MIN_SPREAD_DIFFERENCE : WATER_SIMULATION_MIN_DOWN_DIFFERENCE) * m_voxelHeight;
        if (potentialDifference <= minDifference) {
            return;
        }

        const float_t equalizing = GetEqualizingFlow(from, to, potentialDifference);
        if (!isDown) {
            spreading = equalizing * WATER_SIMULATION_SPREAD_RATE;
            return;
        }

        /// Свободный объём внизу заполняется за тик. Доля грани - квадрат проекции "вниз" на её ось: сумма по граням,
        /// ведущим в одну клетку, не больше единицы, и клетка не переполняется падением сразу с нескольких сторон
        const float_t share = std::min(slope * slope, 1.f);
        const float_t free = std::max(1.f - to.ground - to.mass, 0.f);
        const float_t fallingMass = std::min(equalizing, free);

        falling = share * fallingMass;
        spreading = (equalizing - fallingMass) * WATER_SIMULATION_SPREAD_RATE;
    }

    void WaterSimulation::AddWakeRequest(const SR_MATH_NS::IVector3& coord) {
        if (std::find(m_wakeRequests.begin(), m_wakeRequests.end(), coord) == m_wakeRequests.end()) {
            m_wakeRequests.emplace_back(coord);
        }
    }

    void WaterSimulation::AddReservoirExchange(uint32_t id, int64_t mass, const SR_MATH_NS::IVector3& point) {
        if (id == 0 || mass == 0) {
            return;
        }

        auto&& pIt = m_reservoirExchange.find(id);
        if (pIt != m_reservoirExchange.end()) {
            pIt->second.mass += mass;
            return;
        }
        m_reservoirExchange[id] = WaterSimulationReservoirExchange { mass, point };
    }

    void WaterSimulation::AddTickWakeRequest(Block& block, const SR_MATH_NS::IVector3& coord) {
        auto&& requests = block.tick.wakeRequests;
        if (std::find(requests.begin(), requests.end(), coord) == requests.end()) {
            requests.emplace_back(coord);
        }
    }

    void WaterSimulation::AddTickExchange(Block& block, uint32_t id, int64_t mass, const SR_MATH_NS::IVector3& point) {
        if (id == 0 || mass == 0) {
            return;
        }

        for (auto&& exchange : block.tick.exchanges) {
            if (exchange.id == id) {
                exchange.mass += mass;
                return;
            }
        }
        block.tick.exchanges.emplace_back(Block::TickExchange { id, mass, point });
    }

    bool WaterSimulation::ResetReservoirs(Block& block) const {
        auto&& state = block.tick;
        bool isChanged = false;
        for (auto&& index : state.reservoirCells) {
            const float_t mass = GetMassForLevel(block.height[index], block.ground[index], block.reservoirLevel[index]);
            const int32_t units = static_cast<int32_t>(mass * static_cast<float_t>(UNIT));
            isChanged = isChanged || block.mass[index] != units;
            block.mass[index] = units;
            state.next[index] = units;
        }
        return isChanged;
    }

    void WaterSimulation::TickCell(Block& block, int32_t x, int32_t y, int32_t z, const BoundaryFunction& boundary) {
        auto&& state = block.tick;
        const int32_t index = GetIndex(x, y, z);
        const int32_t massUnits = block.mass[index];
        const Cell self { block.height[index], block.ground[index], static_cast<float_t>(massUnits) / static_cast<float_t>(UNIT) };
        const float_t selfPotential = GetCellPotential(self);
        const bool isReservoir = block.reservoirLevel[index] > NO_RESERVOIR * 0.5f;
        float_t* pFlux = &block.flux[static_cast<uint64_t>(index) * 6];

        constexpr int32_t last = Block::SIZE - 1;

        std::array<float_t, 6> falling = { };
        std::array<float_t, 6> spreading = { };
        /// за гранью активная клетка: массу ей передаёт вторая фаза
        std::array<bool, 6> hasTarget = { };
        /// приток из резервуара за границей блоков по направлению
        std::array<int32_t, 6> inflows = { };
        /// водоём резервуара за границей блоков по направлению
        std::array<uint32_t, 6> boundaryReservoirs = { };
        float_t totalFalling = 0.f;
        float_t totalSpreading = 0.f;

        for (int32_t direction = 0; direction < 6; ++direction) {
            const SR_MATH_NS::IVector3& offset = WATER_SIMULATION_DIRECTIONS[direction];
            SR_MATH_NS::IVector3 next(x + offset.x, y + offset.y, z + offset.z);

            const bool isInside = next.x >= 0 && next.x <= last && next.y >= 0 && next.y <= last && next.z >= 0 && next.z <= last;
            const bool isActive = isInside || state.neighbours[direction];
            if (massUnits == 0 && isActive) {
                continue;
            }

            Cell other;
            float_t otherPotential = 0.f;
            float_t fallingNow = 0.f;
            float_t spreadingNow = 0.f;

            if (isActive) {
                const Block* pTarget = isInside ? &block : state.neighbours[direction];
                if (!isInside) {
                    next = next - offset * Block::SIZE;
                }

                const int32_t targetIndex = GetIndex(next.x, next.y, next.z);
                other = Cell { pTarget->height[targetIndex], pTarget->ground[targetIndex], static_cast<float_t>(pTarget->mass[targetIndex]) / static_cast<float_t>(UNIT) };
                otherPotential = GetCellPotential(other);
                hasTarget[direction] = true;

                GetFlow(self, other, selfPotential, otherPotential, fallingNow, spreadingNow);
            }
            else {
                const SR_MATH_NS::IVector3 point = block.coord * Block::SIZE + next;
                WaterSimulationBoundaryCell boundaryCell;
                if (!boundary || !boundary(point, boundaryCell)) {
                    continue;
                }

                other = Cell { boundaryCell.height, boundaryCell.ground, boundaryCell.mass };
                if (boundaryCell.isReservoir) {
                    other.mass = GetMassForLevel(other.height, other.ground, boundaryCell.reservoirLevel);
                }
                otherPotential = GetCellPotential(other);

                float_t inFalling = 0.f;
                float_t inSpreading = 0.f;
                GetFlow(self, other, selfPotential, otherPotential, fallingNow, spreadingNow);
                GetFlow(other, self, otherPotential, selfPotential, inFalling, inSpreading);
                const float_t inflow = inFalling + inSpreading;

                if (!boundaryCell.isReservoir) {
                    /// Поток меньше порога затишья не будит: разбуженный им блок снова затих бы и будил соседа без конца
                    const float_t calmFlow = static_cast<float_t>(WATER_SIMULATION_CALM_FLOW) / static_cast<float_t>(UNIT);
                    if (fallingNow + spreadingNow > calmFlow || inflow > calmFlow) {
                        AddTickWakeRequest(block, SR_MATH_NS::IVector3(
                            WaterSimulationFloorDiv(point.x, Block::SIZE),
                            WaterSimulationFloorDiv(point.y, Block::SIZE),
                            WaterSimulationFloorDiv(point.z, Block::SIZE)
                        ));
                    }
                    continue;
                }

                /// Резервуар сам не тикает: приток из него считает принимающая клетка
                if (inflow > 0.f && !isReservoir) {
                    const int32_t units = static_cast<int32_t>(inflow * static_cast<float_t>(UNIT));
                    inflows[direction] = units;
                    block.maxFlow = std::max(block.maxFlow, units);
                    AddTickExchange(block, boundaryCell.reservoirId, -static_cast<int64_t>(units), point);
                }

                boundaryReservoirs[direction] = boundaryCell.reservoirId;
            }

            falling[direction] = fallingNow;
            if (1.f - other.ground >= WATER_SIMULATION_MIN_CAPACITY) {
                /// Поток у свободной поверхности против перепада быстро гаснет: иначе инерция перехлёстывает воду через порог
                /// растекания. Инерция потока в неполную клетку - не больше её свободного объёма на грань: клетку наполняют
                /// сразу несколько соседей, и разогнанные, они переполняли бы её, давление подскакивало бы на метры, и вода
                /// качалась бы без конца. Под давлением (затопленный канал) инерция нужна целиком: знак перепада между
                /// соседями там мелко скачет
                const bool isTargetFull = other.mass >= 1.f - other.ground;
                const bool isPressured = self.mass >= 1.f - self.ground && isTargetFull;
                const bool isDriven = (self.height - other.height) + selfPotential - otherPotential > 0.f;

                if (!isDriven) {
                    spreading[direction] = pFlux[direction] * m_inertia * (isPressured ? 1.f : WATER_SIMULATION_UNDRIVEN_INERTIA);
                }
                else if (!isTargetFull) {
                    const float_t free = std::max(1.f - other.ground - other.mass, 0.f);
                    const float_t limit = std::max(spreadingNow, free * WATER_SIMULATION_MOMENTUM_FREE_SHARE);
                    spreading[direction] = std::min(spreadingNow + pFlux[direction] * m_inertia, limit);
                }
                else {
                    spreading[direction] = spreadingNow + pFlux[direction] * m_inertia;
                }
            }

            totalFalling += falling[direction];
            totalSpreading += spreading[direction];
        }

        std::fill(pFlux, pFlux + 6, 0.f);

        std::array<int32_t, 6> outflows = { };

        if (totalFalling + totalSpreading > 0.f) {
            const float_t fallingScale = totalFalling > self.mass ? self.mass / totalFalling : 1.f;
            const float_t left = std::max(self.mass - totalFalling * fallingScale, 0.f);
            const float_t spreadingScale = totalSpreading > left ? left / totalSpreading : 1.f;

            int32_t remaining = massUnits;

            for (int32_t direction = 0; direction < 6 && remaining > 0; ++direction) {
                const float_t flow = falling[direction] * fallingScale + spreading[direction] * spreadingScale;
                const int32_t units = std::min(static_cast<int32_t>(flow * static_cast<float_t>(UNIT)), remaining);
                if (units <= 0) {
                    continue;
                }

                remaining -= units;
                outflows[direction] = units;
                block.maxFlow = std::max(block.maxFlow, units);
                pFlux[direction] = spreading[direction] * spreadingScale;

                /// Без цели - резервуар за границей: принимает любую массу
                if (!hasTarget[direction]) {
                    const SR_MATH_NS::IVector3& offset = WATER_SIMULATION_DIRECTIONS[direction];
                    AddTickExchange(block, boundaryReservoirs[direction], units, block.coord * Block::SIZE + SR_MATH_NS::IVector3(x, y, z) + offset);
                }
            }
        }

        bool hasFlow = false;
        int32_t* pOutflow = &state.outflow[static_cast<uint64_t>(index) * 6];
        for (int32_t direction = 0; direction < 6; ++direction) {
            pOutflow[direction] = outflows[direction] - inflows[direction];
            hasFlow = hasFlow || pOutflow[direction] != 0;
        }

        if (hasFlow) {
            state.flowCells.emplace_back(index);
        }
    }

    void WaterSimulation::ComputeOutflows(Block& block, const BoundaryFunction& boundary) {
        SR_TRACY_ZONE;

        auto&& state = block.tick;

        for (auto&& index : state.flowCells) {
            std::fill_n(state.outflow.begin() + static_cast<int64_t>(index) * 6, 6, 0);
        }
        state.flowCells.clear();
        state.wakeRequests.clear();
        state.exchanges.clear();
        block.maxFlow = 0;

        constexpr int32_t last = Block::SIZE - 1;

        for (int32_t z = 0; z < Block::SIZE; ++z) {
            for (int32_t y = 0; y < Block::SIZE; ++y) {
                for (int32_t x = 0; x < Block::SIZE; ++x) {
                    const int32_t index = GetIndex(x, y, z);
                    const bool isEdge = x == 0 || y == 0 || z == 0 || x == last || y == last || z == last;
                    if (!isEdge && block.mass[index] == 0) {
                        std::fill_n(block.flux.begin() + static_cast<int64_t>(index) * 6, 6, 0.f);
                        continue;
                    }

                    /// Потоки клетки, у которой ни она, ни соседи не менялись, - те же нулевые, что на прошлом тике:
                    /// клетка с потоком помечается изменённой
                    if (!block.isAllAwake && !IsAwake(block, x, y, z)) {
                        continue;
                    }

                    TickCell(block, x, y, z, boundary);
                }
            }
        }
    }

    void WaterSimulation::ApplyFlows(Block& block) {
        SR_TRACY_ZONE;

        auto&& state = block.tick;

        for (auto&& index : state.changedCells) {
            block.changed[index] = 0;
        }
        state.changedCells.clear();
        state.touchedCells.clear();

        constexpr int32_t last = Block::SIZE - 1;

        /// Потоки внутри блока и через границу без активного соседа: ушедшее в резервуар и пришедшее из него
        for (auto&& index : state.flowCells) {
            const int32_t* pOutflow = &state.outflow[static_cast<uint64_t>(index) * 6];
            const int32_t x = index % Block::SIZE;
            const int32_t y = (index / Block::SIZE) % Block::SIZE;
            const int32_t z = index / (Block::SIZE * Block::SIZE);

            for (int32_t direction = 0; direction < 6; ++direction) {
                const int32_t units = pOutflow[direction];
                if (units == 0) {
                    continue;
                }

                state.next[index] -= units;

                const SR_MATH_NS::IVector3& offset = WATER_SIMULATION_DIRECTIONS[direction];
                const SR_MATH_NS::IVector3 next(x + offset.x, y + offset.y, z + offset.z);
                if (next.x >= 0 && next.x <= last && next.y >= 0 && next.y <= last && next.z >= 0 && next.z <= last) {
                    const int32_t target = GetIndex(next.x, next.y, next.z);
                    state.next[target] += units;
                    state.touchedCells.emplace_back(target);
                }
            }

            state.touchedCells.emplace_back(index);
        }

        /// Потоки соседей в этот блок: их пишет первая фаза соседа, вторая только читает
        for (int32_t direction = 0; direction < 6; ++direction) {
            const Block* pNeighbour = state.neighbours[direction];
            if (!pNeighbour) {
                continue;
            }

            const int32_t axis = direction / 2;
            const bool isPositive = direction % 2 == 0;
            const int32_t own = isPositive ? last : 0;
            const int32_t other = isPositive ? 0 : last;
            const int32_t opposite = direction ^ 1;

            for (int32_t b = 0; b < Block::SIZE; ++b) {
                for (int32_t a = 0; a < Block::SIZE; ++a) {
                    int32_t ownIndex = 0;
                    int32_t otherIndex = 0;
                    if (axis == 0) {
                        ownIndex = GetIndex(own, a, b);
                        otherIndex = GetIndex(other, a, b);
                    }
                    else if (axis == 1) {
                        ownIndex = GetIndex(a, own, b);
                        otherIndex = GetIndex(a, other, b);
                    }
                    else {
                        ownIndex = GetIndex(a, b, own);
                        otherIndex = GetIndex(a, b, other);
                    }

                    const int32_t units = pNeighbour->tick.outflow[static_cast<uint64_t>(otherIndex) * 6 + opposite];
                    if (units <= 0) {
                        continue;
                    }

                    state.next[ownIndex] += units;
                    state.touchedCells.emplace_back(ownIndex);
                    block.maxFlow = std::max(block.maxFlow, units);
                }
            }
        }

        bool isMassChanged = false;
        for (auto&& index : state.touchedCells) {
            if (state.next[index] == block.mass[index]) {
                continue;
            }

            /// Клетка резервуара после тика возвращается к его уровню: разность - обмен с водоёмом
            if (block.reservoirLevel[index] > NO_RESERVOIR * 0.5f) {
                const int32_t x = index % Block::SIZE;
                const int32_t y = (index / Block::SIZE) % Block::SIZE;
                const int32_t z = index / (Block::SIZE * Block::SIZE);
                AddTickExchange(block, block.reservoirId[index], static_cast<int64_t>(state.next[index]) - block.mass[index], block.coord * Block::SIZE + SR_MATH_NS::IVector3(x, y, z));
            }

            block.mass[index] = state.next[index];
            isMassChanged = true;

            if (block.changed[index] == 0) {
                block.changed[index] = 1;
                state.changedCells.emplace_back(index);
            }
        }

        for (auto&& index : state.flowCells) {
            const float_t* pFlux = &block.flux[static_cast<uint64_t>(index) * 6];
            const bool hasFlux = pFlux[0] > 0.f || pFlux[1] > 0.f || pFlux[2] > 0.f || pFlux[3] > 0.f || pFlux[4] > 0.f || pFlux[5] > 0.f;
            if (hasFlux && block.changed[index] == 0) {
                block.changed[index] = 1;
                state.changedCells.emplace_back(index);
            }
        }

        ResetReservoirs(block);

        /// Масса, изменённая вне тика (активация, смена уровня резервуара), тоже должна дойти до потребителя: иначе её видно
        /// только после следующего потока в блоке
        block.isChanged = state.isExternallyChanged || isMassChanged;
        block.isAllAwake = false;

        if (block.maxFlow > WATER_SIMULATION_CALM_FLOW) {
            block.calmTicks = 0;
            state.isCalm = false;
            return;
        }

        ++block.calmTicks;
        state.isCalm = block.calmTicks >= m_sleepTicks;
    }

    void WaterSimulation::Tick(const BoundaryFunction& boundary) {
        Tick(boundary, SR_HTYPES_NS::Function<void(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job)>());
    }

    void WaterSimulation::Tick(const BoundaryFunction& boundary,
        const SR_HTYPES_NS::Function<void(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job)>& parallel
    ) {
        SR_TRACY_ZONE;

        m_wakeRequests.clear();
        m_calmBlocks.clear();
        m_reservoirExchange.clear();

        m_order.clear();
        for (auto&& [coord, pBlock] : m_blocks) {
            m_order.emplace_back(pBlock.Get());
        }

        /// Массу и резервуары блока меняют снаружи только вместе с WakeAround: тогда они берутся заново
        for (auto&& pBlock : m_order) {
            auto&& state = pBlock->tick;
            for (int32_t direction = 0; direction < 6; ++direction) {
                state.neighbours[direction] = FindBlock(pBlock->coord + WATER_SIMULATION_DIRECTIONS[direction]);
            }

            /// Между тиками next равна массе прошлого тика: расхождение - масса, изменённая снаружи
            state.isExternallyChanged = false;
            if (pBlock->isAllAwake) {
                state.isExternallyChanged = state.next != pBlock->mass;
                state.next = pBlock->mass;
                state.reservoirCells.clear();
                for (int32_t index = 0; index < Block::VOLUME; ++index) {
                    if (pBlock->reservoirLevel[index] > NO_RESERVOIR * 0.5f) {
                        state.reservoirCells.emplace_back(index);
                    }
                }
            }

            if (ResetReservoirs(*pBlock)) {
                state.isExternallyChanged = true;
            }
        }

        const uint32_t count = static_cast<uint32_t>(m_order.size());

        const SR_HTYPES_NS::Function<void(uint32_t)> computeOutflows = [this, &boundary](uint32_t i) {
            ComputeOutflows(*m_order[i], boundary);
        };
        WaterSimulationRunJobs(count, computeOutflows, parallel);

        const SR_HTYPES_NS::Function<void(uint32_t)> applyFlows = [this](uint32_t i) {
            ApplyFlows(*m_order[i]);
        };
        WaterSimulationRunJobs(count, applyFlows, parallel);

        for (auto&& pBlock : m_order) {
            auto&& state = pBlock->tick;
            for (auto&& coord : state.wakeRequests) {
                AddWakeRequest(coord);
            }
            for (auto&& exchange : state.exchanges) {
                AddReservoirExchange(exchange.id, exchange.mass, exchange.point);
            }
            if (state.isCalm) {
                m_calmBlocks.emplace_back(pBlock->coord);
            }
        }
    }
}

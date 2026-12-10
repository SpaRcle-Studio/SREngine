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

    bool WaterSimulation::IsAwake(const Block& block, int32_t x, int32_t y, int32_t z, const std::array<Block*, 6>& neighbours) {
        if (block.changed[GetIndex(x, y, z)] != 0) {
            return true;
        }

        constexpr int32_t last = Block::SIZE - 1;

        for (int32_t direction = 0; direction < 6; ++direction) {
            const SR_MATH_NS::IVector3& offset = WATER_SIMULATION_DIRECTIONS[direction];
            SR_MATH_NS::IVector3 next(x + offset.x, y + offset.y, z + offset.z);

            const Block* pTarget = &block;
            if (next.x < 0 || next.x > last || next.y < 0 || next.y > last || next.z < 0 || next.z > last) {
                pTarget = neighbours[direction];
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
        m_wakeRequests.clear();
        m_calmBlocks.clear();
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

    float_t WaterSimulation::GetEqualizingFlow(const Cell& from, const Cell& to) const {
        if (from.mass <= 0.f) {
            return 0.f;
        }

        /// Высоты центров вычитаются отдельно: потенциалы на радиусе планеты теряют миллиметры
        const float_t heightDifference = from.height - to.height;

        auto&& difference = [&](float_t flow) -> float_t {
            const Cell giver { from.height, from.ground, from.mass - flow };
            const Cell taker { to.height, to.ground, to.mass + flow };
            return heightDifference + GetCellPotential(giver) - GetCellPotential(taker);
        };

        /// Разность потенциалов кусочно-линейна по перетоку: изломы там, где одна из клеток наполняется ровно до ёмкости
        std::array<float_t, 4> points = { 0.f, from.mass, from.mass - (1.f - from.ground), (1.f - to.ground) - to.mass };
        std::sort(points.begin(), points.end());

        float_t previous = 0.f;
        float_t previousDifference = difference(0.f);
        if (previousDifference <= 0.f) {
            return 0.f;
        }

        for (auto&& point : points) {
            if (point <= previous || point > from.mass) {
                continue;
            }

            const float_t current = difference(point);
            if (current <= 0.f) {
                return previous + (point - previous) * previousDifference / (previousDifference - current);
            }

            previous = point;
            previousDifference = current;
        }

        return from.mass;
    }

    void WaterSimulation::GetFlow(const Cell& from, const Cell& to, float_t& falling, float_t& spreading) const {
        falling = 0.f;
        spreading = 0.f;

        if (from.mass <= 0.f || 1.f - to.ground < WATER_SIMULATION_MIN_CAPACITY) {
            return;
        }

        const float_t slope = (from.height - to.height) / m_voxelHeight;
        const bool isDown = slope > WATER_SIMULATION_DOWN_SLOPE;

        const float_t potentialDifference = (from.height - to.height) + GetCellPotential(from) - GetCellPotential(to);
        /// Порог растекания - для свободной поверхности: под давлением он копился бы вдоль канала в перепад уровней
        const bool isPressured = from.mass >= 1.f - from.ground && to.mass >= 1.f - to.ground;
        const bool isSpreadThreshold = !isDown && !isPressured;
        const float_t minDifference = (isSpreadThreshold ? WATER_SIMULATION_MIN_SPREAD_DIFFERENCE : WATER_SIMULATION_MIN_DOWN_DIFFERENCE) * m_voxelHeight;
        if (potentialDifference <= minDifference) {
            return;
        }

        const float_t equalizing = GetEqualizingFlow(from, to);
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

    void WaterSimulation::ResetReservoirs(Block& block) const {
        for (int32_t index = 0; index < Block::VOLUME; ++index) {
            const float_t level = block.reservoirLevel[index];
            if (level <= NO_RESERVOIR * 0.5f) {
                continue;
            }
            const float_t mass = GetMassForLevel(block.height[index], block.ground[index], level);
            block.mass[index] = static_cast<int32_t>(mass * static_cast<float_t>(UNIT));
            block.next[index] = block.mass[index];
        }
    }

    void WaterSimulation::TickCell(Block& block, int32_t x, int32_t y, int32_t z, const std::array<Block*, 6>& neighbours, const BoundaryFunction& boundary) {
        const int32_t index = GetIndex(x, y, z);
        const int32_t massUnits = block.mass[index];
        const Cell self { block.height[index], block.ground[index], static_cast<float_t>(massUnits) / static_cast<float_t>(UNIT) };
        const bool isReservoir = block.reservoirLevel[index] > NO_RESERVOIR * 0.5f;
        float_t* pFlux = &block.flux[static_cast<uint64_t>(index) * 6];

        constexpr int32_t last = Block::SIZE - 1;

        std::array<float_t, 6> falling = { };
        std::array<float_t, 6> spreading = { };
        std::array<Block*, 6> targets = { };
        std::array<int32_t, 6> targetIndices = { };
        /// водоём резервуара за границей блоков по направлению
        std::array<uint32_t, 6> boundaryReservoirs = { };
        float_t totalFalling = 0.f;
        float_t totalSpreading = 0.f;

        for (int32_t direction = 0; direction < 6; ++direction) {
            const SR_MATH_NS::IVector3& offset = WATER_SIMULATION_DIRECTIONS[direction];
            SR_MATH_NS::IVector3 next(x + offset.x, y + offset.y, z + offset.z);

            const bool isInside = next.x >= 0 && next.x <= last && next.y >= 0 && next.y <= last && next.z >= 0 && next.z <= last;
            const bool isActive = isInside || neighbours[direction];
            if (massUnits == 0 && isActive) {
                continue;
            }

            Cell other;

            if (isActive) {
                Block* pTarget = isInside ? &block : neighbours[direction];
                if (!isInside) {
                    next = next - offset * Block::SIZE;
                }

                const int32_t targetIndex = GetIndex(next.x, next.y, next.z);
                other = Cell { pTarget->height[targetIndex], pTarget->ground[targetIndex], static_cast<float_t>(pTarget->mass[targetIndex]) / static_cast<float_t>(UNIT) };
                targets[direction] = pTarget;
                targetIndices[direction] = targetIndex;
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

                float_t outFalling = 0.f;
                float_t outSpreading = 0.f;
                float_t inFalling = 0.f;
                float_t inSpreading = 0.f;
                GetFlow(self, other, outFalling, outSpreading);
                GetFlow(other, self, inFalling, inSpreading);
                const float_t inflow = inFalling + inSpreading;

                if (!boundaryCell.isReservoir) {
                    /// Поток меньше порога затишья не будит: разбуженный им блок снова затих бы и будил соседа без конца
                    const float_t calmFlow = static_cast<float_t>(WATER_SIMULATION_CALM_FLOW) / static_cast<float_t>(UNIT);
                    if (outFalling + outSpreading > calmFlow || inflow > calmFlow) {
                        AddWakeRequest(SR_MATH_NS::IVector3(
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
                    block.next[index] += units;
                    block.maxFlow = std::max(block.maxFlow, units);
                    AddReservoirExchange(boundaryCell.reservoirId, -static_cast<int64_t>(units), point);
                }

                boundaryReservoirs[direction] = boundaryCell.reservoirId;
            }

            float_t fallingNow = 0.f;
            float_t spreadingNow = 0.f;
            GetFlow(self, other, fallingNow, spreadingNow);

            falling[direction] = fallingNow;
            if (1.f - other.ground >= WATER_SIMULATION_MIN_CAPACITY) {
                /// Поток у свободной поверхности против перепада быстро гаснет: иначе инерция перехлёстывает воду через порог
                /// растекания. Инерция потока в неполную клетку - не больше её свободного объёма на грань: клетку наполняют
                /// сразу несколько соседей, и разогнанные, они переполняли бы её, давление подскакивало бы на метры, и вода
                /// качалась бы без конца. Под давлением (затопленный канал) инерция нужна целиком: знак перепада между
                /// соседями там мелко скачет
                const bool isTargetFull = other.mass >= 1.f - other.ground;
                const bool isPressured = self.mass >= 1.f - self.ground && isTargetFull;
                const bool isDriven = (self.height - other.height) + GetCellPotential(self) - GetCellPotential(other) > 0.f;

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

        if (totalFalling + totalSpreading <= 0.f) {
            return;
        }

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
            block.next[index] -= units;
            block.maxFlow = std::max(block.maxFlow, units);
            pFlux[direction] = spreading[direction] * spreadingScale;

            /// Без цели - резервуар за границей: принимает любую массу
            if (Block* pTarget = targets[direction]) {
                pTarget->next[targetIndices[direction]] += units;
                pTarget->maxFlow = std::max(pTarget->maxFlow, units);
            }
            else {
                const SR_MATH_NS::IVector3& offset = WATER_SIMULATION_DIRECTIONS[direction];
                AddReservoirExchange(boundaryReservoirs[direction], units, block.coord * Block::SIZE + SR_MATH_NS::IVector3(x, y, z) + offset);
            }
        }
    }

    void WaterSimulation::Tick(const BoundaryFunction& boundary) {
        SR_TRACY_ZONE;

        m_wakeRequests.clear();
        m_calmBlocks.clear();
        m_reservoirExchange.clear();

        for (auto&& [coord, pBlock] : m_blocks) {
            ResetReservoirs(*pBlock);
            pBlock->next = pBlock->mass;
            pBlock->maxFlow = 0;
        }

        for (auto&& [coord, pBlock] : m_blocks) {
            std::array<Block*, 6> neighbours = { };
            for (int32_t direction = 0; direction < 6; ++direction) {
                neighbours[direction] = FindBlock(coord + WATER_SIMULATION_DIRECTIONS[direction]);
            }

            constexpr int32_t last = Block::SIZE - 1;

            for (int32_t z = 0; z < Block::SIZE; ++z) {
                for (int32_t y = 0; y < Block::SIZE; ++y) {
                    for (int32_t x = 0; x < Block::SIZE; ++x) {
                        const int32_t index = GetIndex(x, y, z);
                        const bool isEdge = x == 0 || y == 0 || z == 0 || x == last || y == last || z == last;
                        if (!isEdge && pBlock->mass[index] == 0) {
                            std::fill_n(pBlock->flux.begin() + static_cast<int64_t>(index) * 6, 6, 0.f);
                            continue;
                        }

                        /// Потоки клетки, у которой ни она, ни соседи не менялись, - те же нулевые, что на прошлом тике:
                        /// клетка с потоком помечается изменённой
                        if (!pBlock->isAllAwake && !IsAwake(*pBlock, x, y, z, neighbours)) {
                            continue;
                        }

                        TickCell(*pBlock, x, y, z, neighbours, boundary);
                    }
                }
            }
        }

        for (auto&& [coord, pBlock] : m_blocks) {
            pBlock->isChanged = false;
            pBlock->isAllAwake = false;

            for (int32_t index = 0; index < Block::VOLUME; ++index) {
                const float_t* pFlux = &pBlock->flux[static_cast<uint64_t>(index) * 6];
                const bool hasFlux = pFlux[0] > 0.f || pFlux[1] > 0.f || pFlux[2] > 0.f || pFlux[3] > 0.f || pFlux[4] > 0.f || pFlux[5] > 0.f;
                const bool isMassChanged = pBlock->mass[index] != pBlock->next[index];

                pBlock->changed[index] = (isMassChanged || hasFlux) ? 1 : 0;
                pBlock->isChanged = pBlock->isChanged || isMassChanged;

                /// Клетка резервуара после тика возвращается к его уровню: разность - обмен с водоёмом
                if (isMassChanged && pBlock->reservoirLevel[index] > NO_RESERVOIR * 0.5f) {
                    const int32_t x = index % Block::SIZE;
                    const int32_t y = (index / Block::SIZE) % Block::SIZE;
                    const int32_t z = index / (Block::SIZE * Block::SIZE);
                    AddReservoirExchange(pBlock->reservoirId[index], static_cast<int64_t>(pBlock->next[index]) - pBlock->mass[index], coord * Block::SIZE + SR_MATH_NS::IVector3(x, y, z));
                }
            }

            pBlock->mass = pBlock->next;
            ResetReservoirs(*pBlock);

            if (pBlock->maxFlow > WATER_SIMULATION_CALM_FLOW) {
                pBlock->calmTicks = 0;
                continue;
            }

            ++pBlock->calmTicks;
            if (pBlock->calmTicks >= m_sleepTicks) {
                m_calmBlocks.emplace_back(coord);
            }
        }
    }
}

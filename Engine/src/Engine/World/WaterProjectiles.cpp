//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterProjectiles.h>
#include <Engine/World/WaterGrid.h>

namespace SR_CORE_NS {
    /// Доля клетки под грунтом, с которой вода в ней лежит на нём
    static constexpr float_t WATER_PROJECTILE_GROUND = 0.25f;
    /// Доля клетки под грунтом, с которой клетка - твёрдая: вода над ней лежит на ней
    static constexpr float_t WATER_PROJECTILE_SOLID = 0.5f;
    /// Слияние капель - перебор пар: при большем их числе капли не сливаются
    static constexpr uint64_t WATER_PROJECTILE_MAX_MERGED = 128;

    void WaterProjectiles::Clear() {
        m_projectiles.clear();
        m_detached.clear();
        m_index.clear();
        m_coords.clear();
        m_count = 0;
    }

    float_t WaterProjectiles::GetRadius(int64_t mass, float_t cellVolume) {
        const float_t volume = static_cast<float_t>(static_cast<double_t>(mass) / static_cast<double_t>(WaterSimulation::UNIT)) * cellVolume;
        return std::cbrt(3.f * std::max(volume, 0.f) / (4.f * static_cast<float_t>(SR_PI)));
    }

    int64_t WaterProjectiles::GetTotalMass() const {
        int64_t mass = 0;
        for (auto&& projectile : m_projectiles) {
            mass += projectile.mass;
        }
        for (auto&& projectile : m_detached) {
            mass += projectile.mass;
        }
        return mass;
    }

    bool WaterProjectiles::GetNeighbour(uint32_t block, int32_t index, const SR_MATH_NS::IVector3& direction, uint32_t& neighbourBlock, int32_t& neighbourIndex,
        WaterSimulationBoundaryCell& cell, bool& isOutside
    ) const {
        constexpr int32_t size = WaterSimulationBlock::SIZE;
        const SR_MATH_NS::IVector3 local(index % size, (index / size) % size, index / (size * size));
        const SR_MATH_NS::IVector3 next = local + direction;

        if (next.x >= 0 && next.y >= 0 && next.z >= 0 && next.x < size && next.y < size && next.z < size) {
            neighbourBlock = block;
            neighbourIndex = WaterSimulation::GetIndex(next.x, next.y, next.z);
            return true;
        }

        const SR_MATH_NS::IVector3 point = m_coords[block] * size + next;
        const SR_MATH_NS::IVector3 coord = WaterGrid::GetBlockOf(point);
        auto&& pIt = m_index.find(coord);
        if (pIt != m_index.end()) {
            const SR_MATH_NS::IVector3 inBlock = point - coord * size;
            neighbourBlock = pIt->second;
            neighbourIndex = WaterSimulation::GetIndex(inBlock.x, inBlock.y, inBlock.z);
            return true;
        }

        isOutside = m_pBoundary && *m_pBoundary && (*m_pBoundary)(point, cell);
        return false;
    }

    bool WaterProjectiles::IsSupported(uint32_t block, int32_t index) const {
        auto&& state = *m_states[block];
        auto&& simulationBlock = *state.pBlock;
        if (simulationBlock.reservoirLevel[index] > WaterSimulation::NO_RESERVOIR * 0.5f || simulationBlock.ground[index] >= WATER_PROJECTILE_GROUND) {
            return true;
        }

        const float_t minMass = static_cast<float_t>(m_settings.minPointMass) / static_cast<float_t>(WaterSimulation::UNIT);
        uint32_t neighbourBlock = 0;
        int32_t neighbourIndex = 0;
        WaterSimulationBoundaryCell cell;
        bool isOutside = false;

        SR_MATH_NS::IVector3 down(0);
        down.coord[state.downAxis] = state.downSign;

        if (GetNeighbour(block, index, down, neighbourBlock, neighbourIndex, cell, isOutside)) {
            if (m_states[neighbourBlock]->pBlock->ground[neighbourIndex] >= WATER_PROJECTILE_SOLID) {
                return true;
            }
        }
        /// За незагруженной клеткой опору не видно: вода над ней не отрывается
        else if (!isOutside || cell.ground >= WATER_PROJECTILE_SOLID || cell.isReservoir || cell.mass >= minMass) {
            return true;
        }

        for (auto&& direction : WaterGrid::DIRECTIONS) {
            isOutside = false;
            if (!GetNeighbour(block, index, direction, neighbourBlock, neighbourIndex, cell, isOutside) && isOutside && (cell.isReservoir || cell.mass >= minMass)) {
                return true;
            }
        }

        return false;
    }

    void WaterProjectiles::Spread(PointState state, SR_UTILS_NS::Vector<QueueItem>* pVisited) {
        while (!m_queue.empty()) {
            const QueueItem item = m_queue.back();
            m_queue.pop_back();
            if (pVisited) {
                pVisited->emplace_back(item);
            }

            for (auto&& direction : WaterGrid::DIRECTIONS) {
                uint32_t neighbourBlock = 0;
                int32_t neighbourIndex = 0;
                WaterSimulationBoundaryCell cell;
                bool isOutside = false;
                if (!GetNeighbour(item.block, item.index, direction, neighbourBlock, neighbourIndex, cell, isOutside)) {
                    continue;
                }

                auto&& neighbour = m_states[neighbourBlock]->points[neighbourIndex];
                if (neighbour == PointState::Water) {
                    neighbour = state;
                    m_queue.emplace_back(QueueItem { neighbourBlock, neighbourIndex });
                }
            }
        }
    }

    void WaterProjectiles::Detach(WaterSimulation& simulation, const WaterSimulation::BoundaryFunction& boundary, const Settings& settings) {
        SR_TRACY_ZONE;

        m_settings = settings;
        m_pBoundary = &boundary;
        m_index.clear();
        m_coords.clear();
        m_count = 0;

        constexpr int32_t size = WaterSimulationBlock::SIZE;

        for (auto&& [coord, pHolder] : simulation.GetBlocks()) {
            WaterSimulationBlock* pBlock = simulation.FindBlock(coord);
            if (!pBlock) {
                continue;
            }

            if (m_count >= m_states.size()) {
                m_states.emplace_back(SR_UTILS_NS::RawPointerHolder<BlockState>(new BlockState()));
            }

            auto&& state = *m_states[m_count];
            state.pBlock = pBlock;
            state.isTouched = false;

            /// "Вниз" - по высоте клеток: сетка бывает наклонена к нему
            const int32_t origin = WaterSimulation::GetIndex(0, 0, 0);
            const std::array<float_t, 3> slopes = {
                pBlock->height[WaterSimulation::GetIndex(1, 0, 0)] - pBlock->height[origin],
                pBlock->height[WaterSimulation::GetIndex(0, 1, 0)] - pBlock->height[origin],
                pBlock->height[WaterSimulation::GetIndex(0, 0, 1)] - pBlock->height[origin]
            };
            state.downAxis = 0;
            for (int32_t axis = 1; axis < 3; ++axis) {
                if (std::abs(slopes[axis]) > std::abs(slopes[state.downAxis])) {
                    state.downAxis = axis;
                }
            }
            state.downSign = slopes[state.downAxis] > 0.f ? -1 : 1;

            for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
                state.points[index] = pBlock->mass[index] >= settings.minPointMass ? PointState::Water : PointState::None;
            }

            m_index[coord] = m_count;
            m_coords.emplace_back(coord);
            ++m_count;
        }

        m_queue.clear();
        for (uint32_t block = 0; block < m_count; ++block) {
            auto&& points = m_states[block]->points;
            for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
                if (points[index] == PointState::Water && IsSupported(block, index)) {
                    points[index] = PointState::Rested;
                    m_queue.emplace_back(QueueItem { block, index });
                }
            }
        }
        Spread(PointState::Rested, nullptr);

        const SR_MATH_NS::FVector3 voxel = settings.voxelSize;

        for (uint32_t block = 0; block < m_count; ++block) {
            for (int32_t index = 0; index < WaterSimulationBlock::VOLUME; ++index) {
                if (m_states[block]->points[index] != PointState::Water) {
                    continue;
                }

                m_part.clear();
                m_states[block]->points[index] = PointState::Detached;
                m_queue.emplace_back(QueueItem { block, index });
                Spread(PointState::Detached, &m_part);

                int64_t mass = 0;
                for (auto&& item : m_part) {
                    mass += m_states[item.block]->pBlock->mass[item.index];
                }
                if (mass < settings.minDetachMass) {
                    continue;
                }

                SR_MATH_NS::Vector3<double_t> weighted(0.0);
                for (auto&& item : m_part) {
                    auto&& state = *m_states[item.block];
                    const double_t pointMass = static_cast<double_t>(state.pBlock->mass[item.index]);
                    const SR_MATH_NS::IVector3 point = m_coords[item.block] * size + SR_MATH_NS::IVector3(item.index % size, (item.index / size) % size, item.index / (size * size));
                    weighted.x += pointMass * (static_cast<double_t>(point.x) - 0.5) * static_cast<double_t>(voxel.x);
                    weighted.y += pointMass * (static_cast<double_t>(point.y) - 0.5) * static_cast<double_t>(voxel.y);
                    weighted.z += pointMass * (static_cast<double_t>(point.z) - 0.5) * static_cast<double_t>(voxel.z);

                    state.pBlock->mass[item.index] = 0;
                    state.isTouched = true;
                }

                WaterProjectile projectile;
                projectile.mass = mass;
                projectile.position = SR_MATH_NS::FVector3(
                    static_cast<float_t>(weighted.x / static_cast<double_t>(mass)),
                    static_cast<float_t>(weighted.y / static_cast<double_t>(mass)),
                    static_cast<float_t>(weighted.z / static_cast<double_t>(mass))
                );
                m_detached.emplace_back(projectile);
            }
        }

        /// Масса изменена вне тика: блоки и соседи считаются целиком, а вода блока - заново
        for (uint32_t block = 0; block < m_count; ++block) {
            if (m_states[block]->isTouched) {
                m_states[block]->pBlock->isChanged = true;
                simulation.WakeAround(m_coords[block]);
            }
        }

        m_pBoundary = nullptr;
    }

    void WaterProjectiles::AdoptDetached() {
        for (auto&& projectile : m_detached) {
            projectile.id = m_nextId++;
            m_projectiles.emplace_back(projectile);
        }
        m_detached.clear();
    }

    void WaterProjectiles::Return(const WaterProjectile& projectile) {
        WaterProjectile stopped = projectile;
        stopped.velocity = SR_MATH_NS::FVector3(0.f);
        m_projectiles.emplace_back(stopped);
    }

    void WaterProjectiles::Fly(float_t dt, float_t cellVolume, const GravityFunction& gravity, const CollisionFunction& collision, SR_UTILS_NS::Vector<WaterProjectile>& landed) {
        if (m_projectiles.empty()) {
            return;
        }

        SR_TRACY_ZONE;

        for (uint64_t i = 0; i < m_projectiles.size(); ) {
            auto&& projectile = m_projectiles[i];
            const SR_MATH_NS::FVector3 acceleration = gravity(projectile.position);
            const float_t strength = acceleration.Length();
            const SR_MATH_NS::FVector3 down = strength > 1e-4f ? acceleration / strength : SR_MATH_NS::FVector3(0.f, -1.f, 0.f);

            projectile.velocity += acceleration * dt;
            const SR_MATH_NS::FVector3 step = projectile.velocity * dt;
            const SR_MATH_NS::FVector3 bottom = projectile.position + down * GetRadius(projectile.mass, cellVolume);

            SR_MATH_NS::FVector3 hit;
            bool isWaiting = false;
            if (collision(bottom, bottom + step, hit, isWaiting)) {
                WaterProjectile result = projectile;
                result.position = hit;
                landed.emplace_back(result);
                m_projectiles.erase(m_projectiles.begin() + static_cast<int64_t>(i));
                continue;
            }

            /// Клетки впереди не загружены: капля ждёт их на месте, а не пролетает сквозь грунт
            if (isWaiting) {
                projectile.velocity = SR_MATH_NS::FVector3(0.f);
            }
            else {
                projectile.position += step;
            }
            ++i;
        }

        Merge(cellVolume);
    }

    void WaterProjectiles::Merge(float_t cellVolume) {
        bool isMerged = true;
        while (isMerged && m_projectiles.size() <= WATER_PROJECTILE_MAX_MERGED) {
            isMerged = false;
            for (uint64_t i = 0; i < m_projectiles.size() && !isMerged; ++i) {
                for (uint64_t j = i + 1; j < m_projectiles.size(); ++j) {
                    auto&& first = m_projectiles[i];
                    auto&& second = m_projectiles[j];
                    if ((first.position - second.position).Length() >= GetRadius(first.mass, cellVolume) + GetRadius(second.mass, cellVolume)) {
                        continue;
                    }

                    /// Масса и импульс сохраняются
                    const int64_t mass = first.mass + second.mass;
                    const float_t firstShare = static_cast<float_t>(static_cast<double_t>(first.mass) / static_cast<double_t>(mass));
                    first.position = first.position * firstShare + second.position * (1.f - firstShare);
                    first.velocity = first.velocity * firstShare + second.velocity * (1.f - firstShare);
                    first.mass = mass;
                    m_projectiles.erase(m_projectiles.begin() + static_cast<int64_t>(j));
                    isMerged = true;
                    break;
                }
            }
        }
    }

    void WaterProjectiles::Save(SR_HTYPES_NS::Marshal& marshal) const {
        marshal.Write<uint32_t>(static_cast<uint32_t>(m_projectiles.size() + m_detached.size()));

        auto&& write = [&marshal](const WaterProjectile& projectile) {
            marshal.Write<float_t>(projectile.position.x);
            marshal.Write<float_t>(projectile.position.y);
            marshal.Write<float_t>(projectile.position.z);
            marshal.Write<float_t>(projectile.velocity.x);
            marshal.Write<float_t>(projectile.velocity.y);
            marshal.Write<float_t>(projectile.velocity.z);
            marshal.Write<int64_t>(projectile.mass);
        };

        for (auto&& projectile : m_projectiles) {
            write(projectile);
        }
        for (auto&& projectile : m_detached) {
            write(projectile);
        }
    }

    bool WaterProjectiles::Load(SR_HTYPES_NS::Marshal& marshal) {
        auto&& hasBytes = [&marshal](uint64_t bytes) {
            return marshal.GetPosition() <= marshal.Size() && marshal.Size() - marshal.GetPosition() >= bytes;
        };

        if (!hasBytes(sizeof(uint32_t))) {
            return false;
        }

        const uint32_t count = marshal.Read<uint32_t>();
        if (!hasBytes(static_cast<uint64_t>(count) * (sizeof(float_t) * 6 + sizeof(int64_t)))) {
            return false;
        }

        m_projectiles.clear();
        m_detached.clear();

        for (uint32_t i = 0; i < count; ++i) {
            WaterProjectile projectile;
            projectile.id = m_nextId++;
            projectile.position.x = marshal.Read<float_t>();
            projectile.position.y = marshal.Read<float_t>();
            projectile.position.z = marshal.Read<float_t>();
            projectile.velocity.x = marshal.Read<float_t>();
            projectile.velocity.y = marshal.Read<float_t>();
            projectile.velocity.z = marshal.Read<float_t>();
            projectile.mass = marshal.Read<int64_t>();
            m_projectiles.emplace_back(projectile);
        }

        return true;
    }
}

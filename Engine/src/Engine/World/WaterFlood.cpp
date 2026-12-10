//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterFlood.h>
#include <Engine/World/WaterGrid.h>

namespace SR_CORE_NS {
    /// Семена, уровни которых ближе, - один водоём (м)
    static constexpr float_t WATER_LEVEL_TOLERANCE = 0.05f;

    bool WaterFlood::FloodTo(WaterBlock& block, int32_t index, float_t level, float_t voxelHeight) {
        if (block.fill[index] > 0) {
            return false;
        }

        const uint8_t fill = WaterGrid::CellFill(block.ground[index], level - block.height[index], voxelHeight);
        if (fill == 0) {
            return false;
        }

        block.fill[index] = fill;
        block.level[index] = level;
        block.floodGroup[index] = m_group;
        m_queue.emplace_back(FloodPoint { &block, index });
        return true;
    }

    float_t WaterFlood::GetOutlet(const WaterBlock& block, int32_t index, float_t level, float_t voxelHeight) const {
        /// Вода заливки для симуляции - резервуар: сток в блок симуляции опустошил бы её, пока симуляция его наполняет
        if (block.isSimulated) {
            return level;
        }

        const float_t height = block.height[index];

        if (block.fill[index] > 0 || block.source[index] != 0) {
            const float_t waterLevel = block.fill[index] > 0 ? block.level[index] : height + block.depth[index];
            return waterLevel < level - WATER_LEVEL_TOLERANCE ? waterLevel : level;
        }

        if (WaterGrid::CellFill(block.ground[index], level - height, voxelHeight) == 0) {
            return level;
        }

        /// Пустота здесь была и без правок: вода растекалась бы дальше по рельефу
        if (WaterGrid::CellFill(block.originalGround[index], level - height, voxelHeight) > 0) {
            return std::min(level, WaterGrid::GroundTop(block.originalGround[index], height, voxelHeight));
        }

        return level;
    }

    void WaterFlood::AddSeed(WaterBlock& block, int32_t index, float_t level, bool isSource) {
        m_seeds.emplace_back(FloodSeed { &block, index, level, isSource });

        for (auto&& existing : m_levels) {
            if (std::abs(existing - level) <= WATER_LEVEL_TOLERANCE) {
                return;
            }
        }
        m_levels.emplace_back(level);
    }

    WaterBlock* WaterFlood::FindNeighbourPoint(WaterBlock& block, int32_t index, const SR_MATH_NS::IVector3& direction, int32_t& neighbourIndex) {
        constexpr int32_t last = WaterBlock::SIZE - 1;

        SR_MATH_NS::IVector3 next(
            index % WaterBlock::SIZE + direction.x,
            (index / WaterBlock::SIZE) % WaterBlock::SIZE + direction.y,
            index / (WaterBlock::SIZE * WaterBlock::SIZE) + direction.z
        );
        WaterBlock* pTarget = &block;

        if (next.x < 0 || next.x > last || next.y < 0 || next.y > last || next.z < 0 || next.z > last) {
            auto&& pIt = m_pBlocks->find(block.coord + direction);
            if (pIt == m_pBlocks->end()) {
                return nullptr;
            }
            pTarget = pIt->second.Get();
            next = next - direction * WaterBlock::SIZE;
        }

        neighbourIndex = WaterGrid::BlockIndex(next.x, next.y, next.z);
        return pTarget;
    }

    void WaterFlood::FloodLevel(float_t sourceLevel, float_t voxelHeight) {
        ++m_group;

        const uint64_t start = m_queue.size();
        m_spillHeap.clear();

        for (auto&& seed : m_seeds) {
            if (std::abs(seed.level - sourceLevel) <= WATER_LEVEL_TOLERANCE) {
                FloodTo(*seed.pBlock, seed.index, seed.isSource ? seed.level : sourceLevel, voxelHeight);
            }
        }

        for (uint64_t head = start; head < m_queue.size(); ++head) {
            const FloodPoint point = m_queue[head];

            for (auto&& direction : WaterGrid::DIRECTIONS) {
                int32_t index = 0;
                WaterBlock* pTarget = FindNeighbourPoint(*point.pBlock, point.index, direction, index);
                if (!pTarget) {
                    continue;
                }

                if (pTarget->isTouched && !pTarget->isSimulated && pTarget->source[index] == 0 && pTarget->fill[index] == 0 &&
                    WaterGrid::CellFill(pTarget->originalGround[index], sourceLevel - pTarget->height[index], voxelHeight) == 0
                ) {
                    FloodTo(*pTarget, index, sourceLevel, voxelHeight);
                    continue;
                }

                const float_t outlet = GetOutlet(*pTarget, index, sourceLevel, voxelHeight);
                if (outlet < sourceLevel) {
                    const float_t floor = WaterGrid::GroundTop(point.pBlock->ground[point.index], point.pBlock->height[point.index], voxelHeight);
                    m_spillHeap.emplace_back(SpillPoint { point, std::max(outlet, floor) });
                }
            }
        }

        if (m_spillHeap.empty()) {
            return;
        }

        /// Вода в точке стоит не выше уровня, на котором она утекает в сток: наименьший по путям до стока наибольший
        /// уровень дна на пути
        for (uint64_t i = start; i < m_queue.size(); ++i) {
            m_queue[i].pBlock->level[m_queue[i].index] = std::numeric_limits<float_t>::max();
        }

        auto&& isHigher = [](const SpillPoint& left, const SpillPoint& right) {
            return left.level > right.level;
        };

        for (auto&& spill : m_spillHeap) {
            float_t& level = spill.point.pBlock->level[spill.point.index];
            level = std::min(level, spill.level);
        }
        std::make_heap(m_spillHeap.begin(), m_spillHeap.end(), isHigher);

        while (!m_spillHeap.empty()) {
            std::pop_heap(m_spillHeap.begin(), m_spillHeap.end(), isHigher);
            const SpillPoint spill = m_spillHeap.back();
            m_spillHeap.pop_back();

            if (spill.level > spill.point.pBlock->level[spill.point.index]) {
                continue;
            }

            for (auto&& direction : WaterGrid::DIRECTIONS) {
                int32_t index = 0;
                WaterBlock* pTarget = FindNeighbourPoint(*spill.point.pBlock, spill.point.index, direction, index);
                if (!pTarget || pTarget->floodGroup[index] != m_group || pTarget->fill[index] == 0) {
                    continue;
                }

                const float_t level = std::max(spill.level, WaterGrid::GroundTop(pTarget->ground[index], pTarget->height[index], voxelHeight));
                if (level < pTarget->level[index]) {
                    pTarget->level[index] = level;
                    m_spillHeap.emplace_back(SpillPoint { FloodPoint { pTarget, index }, level });
                    std::push_heap(m_spillHeap.begin(), m_spillHeap.end(), isHigher);
                }
            }
        }

        for (uint64_t i = start; i < m_queue.size(); ++i) {
            WaterBlock& block = *m_queue[i].pBlock;
            const int32_t index = m_queue[i].index;

            if (block.source[index] != 0) {
                block.level[index] = block.height[index] + block.depth[index];
                continue;
            }

            const float_t level = std::min(sourceLevel, block.level[index]);
            block.fill[index] = WaterGrid::CellFill(block.ground[index], level - block.height[index], voxelHeight);
            block.level[index] = level;
        }
    }

    void WaterFlood::Flood(SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>& blocks, float_t voxelHeight) {
        SR_TRACY_ZONE;

        m_pBlocks = &blocks;
        m_queue.clear();
        m_seeds.clear();
        m_levels.clear();
        m_group = 0;

        for (auto&& [coord, pBlock] : blocks) {
            if (pBlock->isTouched && !pBlock->isSimulated) {
                pBlock->fill.fill(0);
                pBlock->floodGroup.fill(0);
            }
        }

        constexpr int32_t last = WaterBlock::SIZE - 1;

        for (auto&& [coord, pBlock] : blocks) {
            if (!pBlock->isTouched || pBlock->isSimulated) {
                continue;
            }

            for (int32_t index = 0; index < WaterBlock::VOLUME; ++index) {
                if (pBlock->source[index] != 0) {
                    AddSeed(*pBlock, index, pBlock->height[index] + pBlock->depth[index], true);
                }
            }

            for (int32_t direction = 0; direction < static_cast<int32_t>(WaterGrid::DIRECTIONS.size()); ++direction) {
                auto&& pIt = blocks.find(coord + WaterGrid::DIRECTIONS[direction]);
                if (pIt == blocks.end()) {
                    continue;
                }

                const WaterBlock* pNeighbour = pIt->second.Get();
                if (pNeighbour->isTouched && !pNeighbour->isSimulated) {
                    continue;
                }

                const int32_t faceAxis = direction / 2;
                const bool isPositive = direction % 2 == 0;

                for (int32_t b = 0; b < WaterBlock::SIZE; ++b) {
                    for (int32_t a = 0; a < WaterBlock::SIZE; ++a) {
                        const int32_t own = isPositive ? last : 0;
                        const int32_t other = isPositive ? 0 : last;

                        int32_t ownIndex = 0;
                        int32_t otherIndex = 0;
                        if (faceAxis == 0) {
                            ownIndex = WaterGrid::BlockIndex(own, a, b);
                            otherIndex = WaterGrid::BlockIndex(other, a, b);
                        }
                        else if (faceAxis == 1) {
                            ownIndex = WaterGrid::BlockIndex(a, own, b);
                            otherIndex = WaterGrid::BlockIndex(a, other, b);
                        }
                        else {
                            ownIndex = WaterGrid::BlockIndex(a, b, own);
                            otherIndex = WaterGrid::BlockIndex(a, b, other);
                        }

                        if (pNeighbour->fill[otherIndex] > 0) {
                            AddSeed(*pBlock, ownIndex, pNeighbour->level[otherIndex], false);
                        }
                    }
                }
            }
        }

        /// Выше уровень - раньше: точку, до которой доходят два водоёма, занимает более высокий
        std::sort(m_levels.begin(), m_levels.end(), [](float_t left, float_t right) {
            return left > right;
        });
        for (auto&& level : m_levels) {
            FloodLevel(level, voxelHeight);
        }

        m_queue.clear();
        m_pBlocks = nullptr;
    }
}

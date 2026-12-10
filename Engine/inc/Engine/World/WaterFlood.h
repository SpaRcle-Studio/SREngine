//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_FLOOD_H
#define SR_ENGINE_WORLD_WATER_FLOOD_H

#include <Engine/World/WaterBlock.h>

namespace SR_CORE_NS {
    /// Заливка блоков с правками: пустые точки, связанные пустыми точками с водой водоёма, получают воду ниже уровня
    /// этого водоёма. Семена - источники блоков с правками и вода соседних блоков без правок на общих гранях; уровни
    /// обходятся от высокого к низкому. Блоки без правок и блоки симуляции не меняются, блоки симуляции - стены.
    class WaterFlood {
    public:
        /// Пересчитывает fill, level и floodGroup всех блоков с правками без симуляции
        void Flood(SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>& blocks, float_t voxelHeight);

    private:
        struct FloodPoint {
            WaterBlock* pBlock = nullptr;
            int32_t index = 0;
        };

        struct FloodSeed {
            WaterBlock* pBlock = nullptr;
            int32_t index = 0;
            float_t level = 0.f;
            /// вода водоёма без правок: стоит на своём уровне, даже если заливка от неё опустилась
            bool isSource = false;
        };

        struct SpillPoint {
            FloodPoint point;
            /// уровень, выше которого вода из точки утекает в сток
            float_t level = 0.f;
        };

    private:
        void AddSeed(WaterBlock& block, int32_t index, float_t level, bool isSource);
        /// Заливка от семян одного уровня. Пустота, свободная и без правок, и вода ниже - стоки: вода утекла бы туда,
        /// поэтому в каждой точке стоит не выше уровня, на котором из неё можно дойти до стока
        void FloodLevel(float_t sourceLevel, float_t voxelHeight);
        SR_NODISCARD WaterBlock* FindNeighbourPoint(WaterBlock& block, int32_t index, const SR_MATH_NS::IVector3& direction, int32_t& neighbourIndex);
        /// Точка выше уровня, куда вода не идёт, - level; ниже - высота, до которой опускается уровень
        SR_NODISCARD float_t GetOutlet(const WaterBlock& block, int32_t index, float_t level, float_t voxelHeight) const;
        bool FloodTo(WaterBlock& block, int32_t index, float_t level, float_t voxelHeight);

    private:
        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>* m_pBlocks = nullptr;
        SR_UTILS_NS::Vector<FloodPoint> m_queue;
        SR_UTILS_NS::Vector<FloodSeed> m_seeds;
        /// Уровни семян с точностью WATER_LEVEL_TOLERANCE
        SR_UTILS_NS::Vector<float_t> m_levels;
        SR_UTILS_NS::Vector<SpillPoint> m_spillHeap;
        uint16_t m_group = 0;

    };
}

#endif //SR_ENGINE_WORLD_WATER_FLOOD_H

//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_STORE_H
#define SR_ENGINE_WORLD_WATER_STORE_H

#include <Engine/World/WaterBlock.h>

#include <Utils/Types/FlatHashMap.h>
#include <Utils/Types/Marshal.h>

namespace SR_CORE_NS {
    /// Опускание водоёма конечного объёма (WaterLake::appliedDrop), при котором посчитана масса блока
    struct WaterStoredLake {
        uint32_t id = 0;
        float_t drop = 0.f;
    };

    /// Вода блоков симуляции вне загруженных: точная масса точек (WaterSimulation::UNIT) сериями одинаковых значений и
    /// опускание водоёмов блока, при котором она посчитана. Остальное блок воды получает заново из запроса плотности
    class WaterStore {
    public:
        using Mass = std::array<int32_t, WaterBlock::VOLUME>;

    public:
        void Store(const SR_MATH_NS::IVector3& coord, const Mass& mass, const SR_UTILS_NS::Vector<WaterStoredLake>& lakes);
        /// Блок уходит из хранилища; false - его там нет
        bool Take(const SR_MATH_NS::IVector3& coord, Mass& mass, SR_UTILS_NS::Vector<WaterStoredLake>& lakes);
        SR_NODISCARD bool Contains(const SR_MATH_NS::IVector3& coord) const;
        void Clear();

        SR_NODISCARD uint64_t GetBlocksCount() const noexcept { return m_blocks.size(); }
        /// Байт серий массы и водоёмов всех блоков
        SR_NODISCARD uint64_t GetDataSize() const;

        void Save(SR_HTYPES_NS::Marshal& marshal) const;
        /// false - данные испорчены или обрезаны, хранилище не меняется
        bool Load(SR_HTYPES_NS::Marshal& marshal);

    private:
        struct Block {
            /// пары: число точек подряд, их масса
            SR_UTILS_NS::Vector<int32_t> runs;
            SR_UTILS_NS::Vector<WaterStoredLake> lakes;
        };

        static void Encode(const Mass& mass, SR_UTILS_NS::Vector<int32_t>& runs);
        SR_NODISCARD static bool Decode(const SR_UTILS_NS::Vector<int32_t>& runs, Mass& mass);

    private:
        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, Block> m_blocks;

    };
}

#endif //SR_ENGINE_WORLD_WATER_STORE_H

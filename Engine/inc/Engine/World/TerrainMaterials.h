//
// Created by Monika on 12.12.2026.
//

#ifndef SR_ENGINE_WORLD_TERRAIN_MATERIALS_H
#define SR_ENGINE_WORLD_TERRAIN_MATERIALS_H

#include <Engine/stdInclude.h>

#include <Utils/Serialization/Serializable.h>

namespace SR_CORE_NS {
    /// Материалы грунта - id 0..254, которые выдаёт шейдер плотности; что они значат, решает игра.
    /// Воксель, вершина marching cubes и палитра чанка хранят до SR_TERRAIN_MATERIAL_SLOTS материалов:
    /// id и веса по 8 бит, упакованные в uint32 (слот i - биты 8i..8i+7), как в MarchingCubes/materials.srsl
    static constexpr uint32_t SR_TERRAIN_MATERIAL_NONE = 255;
    static constexpr uint32_t SR_TERRAIN_MATERIAL_SLOTS = 4;
    static constexpr uint32_t SR_TERRAIN_MATERIAL_COUNT = 256;

    namespace TerrainMaterials {
        SR_NODISCARD constexpr uint32_t GetPacked(uint32_t packed, uint32_t slot) noexcept {
            return (packed >> (slot * 8)) & 0xFFu;
        }

        SR_NODISCARD constexpr uint32_t SetPacked(uint32_t packed, uint32_t slot, uint32_t value) noexcept {
            return (packed & ~(0xFFu << (slot * 8))) | ((value & 0xFFu) << (slot * 8));
        }

        /// Все слоты пусты
        static constexpr uint32_t SR_TERRAIN_MATERIAL_NONE_IDS = 0xFFFFFFFFu;
    }

    /// Состав грунта в точке: материалы по убыванию доли, доли в сумме 1. Пусто - поверхности рядом нет
    struct TerrainMaterialSample : public SR_UTILS_NS::Serializable {
        SR_STRUCT()
    public:
        /// @method @evaluate
        SR_NODISCARD uint32_t GetCount() const noexcept { return static_cast<uint32_t>(ids.size()); }
        /// @method @evaluate
        SR_NODISCARD uint32_t GetId(uint32_t index) const noexcept { return index < ids.size() ? ids[index] : SR_TERRAIN_MATERIAL_NONE; }
        /// @method @evaluate
        SR_NODISCARD float_t GetWeightAt(uint32_t index) const noexcept { return index < weights.size() ? weights[index] : 0.f; }
        /// Доля материала id, 0 - его нет
        /// @method @evaluate
        SR_NODISCARD float_t GetWeight(uint32_t id) const noexcept;

        /// Накопленные доли по id в состав: нули выбрасываются, остальное нормируется и сортируется
        void Assign(const std::array<float_t, SR_TERRAIN_MATERIAL_COUNT>& accumulated);

    public:
        SR_UTILS_NS::Vector<uint32_t> ids;
        SR_UTILS_NS::Vector<float_t> weights;
    };
}

#endif //SR_ENGINE_WORLD_TERRAIN_MATERIALS_H

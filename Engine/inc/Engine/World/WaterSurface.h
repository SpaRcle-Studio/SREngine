//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_SURFACE_H
#define SR_ENGINE_WORLD_WATER_SURFACE_H

#include <Engine/World/WaterBlock.h>
#include <Engine/World/WaterLakes.h>
#include <Engine/World/TerrainChunkDataMarchingCubesGenerator.h>

#include <Utils/ECS/GameObject.h>

namespace SR_GTYPES_NS {
    class ProceduralMesh;
}

namespace SR_CORE_NS {
    /// Сколько блоков с правками шейдер поверхности различает поточечно (размер массивов ShaderGlobals)
    static constexpr uint32_t SR_WATER_MAX_SURFACE_BLOCKS = 64;

    /// Поверхность водоёмов - сетка колец вокруг наблюдателя (объект "Water Surface" под пулом чанков), вершины ставит на
    /// уровень воды шейдер материала. Где заливка или симуляция разошлись с водоёмом, шейдер берёт их результат по
    /// столбцам ближайших блоков (ShaderGlobals); опущенные уровни водоёмов конечного объёма - тоже через ShaderGlobals.
    class WaterSurface : public SR_UTILS_NS::NonCopyable {
    public:
        void Update(Terrain& terrain, const SR_UTILS_NS::Path& material, SR_UTILS_NS::StringAtom layer, uint32_t rings, uint32_t segments,
            float_t innerRadius, float_t distance);
        /// Столбцы блоков для шейдера: ближайшие к блоку наблюдателя center в радиусе radius; блоки симуляции - первыми,
        /// если их рисуют меши (hasMeshes)
        void UpdateBlocks(const Terrain& terrain, const SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>>& blocks,
            const SR_MATH_NS::IVector3& center, uint32_t radius, bool hasMeshes);
        /// Набор или данные блоков изменились: на следующем UpdateBlocks они отдаются шейдеру заново
        void MarkBlocksDirty() { m_isBlocksDirty = true; }
        /// Опущенные уровни водоёмов конечного объёма
        void UpdateLakes(const WaterLakes& lakes);
        void Destroy();

        /// Столбцы блока для шейдера поверхности: есть ли вода у поверхности водоёма
        static void BuildColumns(const Terrain& terrain, WaterBlock& block);

    private:
        void BuildMesh(float_t radius, uint32_t rings, uint32_t segments, float_t innerRadius, float_t distance);
        void UpdateShaderGlobals(const Terrain& terrain);

    private:
        struct BlockKey {
            SR_MATH_NS::IVector3 coord;
            uint64_t version = 0;
        };

        SR_UTILS_NS::GameObject::Ptr m_object;
        SR_HTYPES_NS::Ref<SR_GTYPES_NS::ProceduralMesh> m_mesh;
        /// Радиус сферы, под который построена сетка (0 - плоский мир)
        float_t m_meshRadius = -1.f;
        uint32_t m_meshRings = 0;
        uint32_t m_meshSegments = 0;

        /// Параметры плотности, отданные шейдеру через ShaderGlobals
        SR_UTILS_NS::Vector<TerrainDensityParameter> m_appliedParameters;

        /// Блок наблюдателя, для которого выбраны блоки шейдера (ближайшие)
        SR_MATH_NS::IVector3 m_blocksCenter;
        bool m_isBlocksDirty = true;
        /// Блоки, отданные шейдеру: одинаковый набор не загружается повторно
        SR_UTILS_NS::Vector<BlockKey> m_blocks;
        SR_UTILS_NS::Vector<const WaterBlock*> m_candidates;
        /// Блоков больше, чем принимает шейдер (по прошлому UpdateBlocks)
        bool m_isBlocksOverflow = false;
        /// Опущенных водоёмов больше, чем принимает шейдер (по прошлому UpdateLakes)
        bool m_isLakesOverflow = false;

    };
}

#endif //SR_ENGINE_WORLD_WATER_SURFACE_H

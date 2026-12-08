//
// Created by Monika on 08.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_SYSTEM_H
#define SR_ENGINE_WORLD_WATER_SYSTEM_H

#include <Engine/World/Terrain.h>
#include <Engine/World/TerrainChunkDataMarchingCubesGenerator.h>
#include <Engine/World/TerrainDensityQueries.h>

#include <Utils/ECS/Component.h>
#include <Utils/ECS/GameObject.h>
#include <Utils/Types/FlatHashMap.h>
#include <Utils/Types/RawPointerHolder.h>

namespace SR_GTYPES_NS {
    class ProceduralMesh;
}

namespace SR_CORE_NS {
    /// Глубина под поверхностью водоёма в точке без водоёма или вне загруженных блоков
    static constexpr float_t SR_WATER_NO_DEPTH = -1e6f;

    /// Вода в блоке правок плотности террейна: SR_TERRAIN_EDIT_BLOCK_SIZE^3 точек сетки LOD0, индекс (z * size + y) * size + x
    struct WaterBlock {
        static constexpr int32_t SIZE = SR_TERRAIN_EDIT_BLOCK_SIZE;
        static constexpr int32_t VOLUME = SIZE * SIZE * SIZE;

        SR_MATH_NS::IVector3 coord;
        /// заполненность точки водой, 255 - полная
        std::array<uint8_t, VOLUME> fill = { };
        /// глубина точки под поверхностью своего водоёма (м), выше поверхности - отрицательная, SR_WATER_NO_DEPTH - водоёма нет
        std::array<float_t, VOLUME> depth = { };
        /// растёт при каждом изменении блока
        uint64_t version = 0;
        /// Terrain::GetDensityRevision плотности, по которой посчитан блок
        uint64_t densityRevision = 0;
        /// номер игрока, симулирующего блок; 0 - блок не симулируется
        uint32_t owner = 0;
        bool hasWater = false;
    };

    /// Вода на террейне (компонент на объекте с Terrain). Водоёмы задаёт игра двумя функциями уровня воды:
    /// компьютом waterShader (те же константы, что у шейдера плотности; пишет в SSBO values глубину точки под
    /// поверхностью водоёма в метрах или SR_WATER_NO_DEPTH) и хуками шейдера поверхности (Water/water-surface.srsl).
    /// Вокруг наблюдателя блоки воды считаются запросами плотности (TerrainDensityQueries) и пересчитываются после
    /// правок плотности. Вода стоит в пустой точке ниже уровня водоёма.
    /// Поверхность - сетка колец вокруг наблюдателя, вершины ставит на уровень воды шейдер материала surfaceMaterial.
    /// @category(World)
    class WaterSystem : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        SR_CLASS()
    public:
        void Update(float_t dt) override;
        void OnDisable() override;
        void OnDestroy() override;

        SR_NODISCARD bool ExecuteInEditMode() const override { return true; }

        /// Глубина мировой точки под поверхностью водоёма в метрах: > 0 - ниже поверхности, SR_WATER_NO_DEPTH - водоёма
        /// нет или блок не загружен
        /// @method @evaluate
        SR_NODISCARD float_t GetDepthAt(const SR_MATH_NS::FVector3& position) const;
        /// Заполненность водой мировой точки, 0..1
        /// @method @evaluate
        SR_NODISCARD float_t GetFillAt(const SR_MATH_NS::FVector3& position) const;
        /// @method @evaluate
        SR_NODISCARD bool IsUnderwater(const SR_MATH_NS::FVector3& position) const;
        /// Расстояние по лучу (мировые координаты) до поверхности воды, -1 - не попал. Из воды - 0
        /// @method @evaluate
        SR_NODISCARD float_t RayCast(const SR_MATH_NS::FVector3& origin, const SR_MATH_NS::FVector3& direction, float_t maxDistance) const;

        SR_NODISCARD const WaterBlock* FindBlock(const SR_MATH_NS::IVector3& coord) const;
        SR_NODISCARD uint32_t GetBlocksCount() const noexcept { return static_cast<uint32_t>(m_blocks.size()); }

    private:
        SR_NODISCARD Terrain* GetTerrain() const;

        void UpdateDensityChanges(Terrain& terrain);
        void RequestBlocks(Terrain& terrain, const SR_MATH_NS::IVector3& center);
        void ReleaseFarBlocks(const SR_MATH_NS::IVector3& center);
        void ApplyQueryResult(Terrain& terrain, const TerrainDensityQueryResult& result);

        void UpdateSurface(Terrain& terrain);
        void BuildSurfaceMesh(float_t radius);
        void UpdateShaderGlobals(const Terrain& terrain);
        void DestroySurface();

        /// Точка сетки террейна, ближайшая к точке в координатах террейна
        SR_NODISCARD SR_MATH_NS::IVector3 GetNearestPoint(const Terrain& terrain, const SR_MATH_NS::FVector3& localPosition) const;
        SR_NODISCARD SR_MATH_NS::FVector3 GetPointPosition(const Terrain& terrain, const SR_MATH_NS::IVector3& point) const;
        SR_NODISCARD static SR_MATH_NS::IVector3 GetBlockOf(const SR_MATH_NS::IVector3& point);

    private:
        /// @property @tooltip(Компьют уровня воды: константы - как у шейдера плотности террейна, в SSBO values - глубина точки под поверхностью водоёма в метрах или -1e6)
        /// @customArgs(pick: enabled, filter name: Shader, relative: resources)
        /// @customArg(filter value: srsl)
        SR_UTILS_NS::Path m_waterShader;
        /// @property @tooltip(Материал поверхности воды: шейдер на основе Engine/Shaders/Water/water-surface.srsl)
        /// @customArgs(pick: enabled, filter name: Material, relative: resources)
        /// @customArg(filter value: mat)
        SR_UTILS_NS::Path m_surfaceMaterial;
        /// @property @tooltip(Слой объекта поверхности: полупрозрачный слой рисуется поверх сцены после объёмных эффектов)
        SR_UTILS_NS::StringAtom m_surfaceLayer = "Water";
        /// @property @range(0, 8) @tooltip(Блоки воды загружаются в кубе с таким радиусом в блоках вокруг наблюдателя)
        uint32_t m_blocksRadius = 2;
        /// @property @range(1, 16) @tooltip(Сколько запросов блоков может быть на GPU одновременно)
        uint32_t m_maxQueriesInFlight = 4;
        /// @property @group(Surface) @range(8, 512) @tooltip(Колец сетки поверхности от наблюдателя до surfaceDistance)
        uint32_t m_surfaceRings = 96;
        /// @property @group(Surface) @range(8, 1024) @tooltip(Вершин в кольце сетки поверхности)
        uint32_t m_surfaceSegments = 160;
        /// @property @group(Surface) @tooltip(Радиус первого кольца сетки поверхности в метрах; кольца растут геометрически)
        float_t m_surfaceInnerRadius = 0.5f;
        /// @property @group(Surface) @tooltip(Радиус последнего кольца сетки поверхности в метрах по поверхности)
        float_t m_surfaceDistance = 12000.f;

    private:
        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>> m_blocks;
        struct DirtyBlock {
            SR_MATH_NS::IVector3 coord;
            /// результат запроса с плотностью не старше этой ревизии снимает пометку
            uint64_t densityRevision = 0;
        };

        /// Блоки, плотность которых изменилась после расчёта; старые данные остаются до нового результата
        SR_UTILS_NS::Vector<DirtyBlock> m_dirtyBlocks;
        /// Параметры плотности, отданные шейдеру поверхности через ShaderGlobals
        SR_UTILS_NS::Vector<TerrainDensityParameter> m_appliedParameters;
        TerrainDensityQueries m_queries;
        uint64_t m_densityRevision = 0;
        uint64_t m_nextVersion = 0;

        SR_UTILS_NS::GameObject::Ptr m_surfaceObject;
        SR_HTYPES_NS::Ref<SR_GTYPES_NS::ProceduralMesh> m_surfaceMesh;
        /// Радиус сферы, под который построена сетка поверхности (0 - плоский мир)
        float_t m_surfaceMeshRadius = -1.f;
        uint32_t m_surfaceMeshRings = 0;
        uint32_t m_surfaceMeshSegments = 0;

    };
}

#endif //SR_ENGINE_WORLD_WATER_SYSTEM_H

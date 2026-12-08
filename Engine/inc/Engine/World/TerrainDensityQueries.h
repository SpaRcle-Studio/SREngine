//
// Created by Monika on 08.12.2026.
//

#ifndef SR_ENGINE_WORLD_TERRAIN_DENSITY_QUERIES_H
#define SR_ENGINE_WORLD_TERRAIN_DENSITY_QUERIES_H

#include <Engine/World/Terrain.h>

#include <Graphics/Memory/SSBO.h>
#include <Graphics/Types/ComputeShader.h>

namespace SR_CORE_NS {
    /// Точек запроса по оси: блок правок плотности и по точке соседних блоков с каждой стороны сверху
    static constexpr int32_t SR_TERRAIN_DENSITY_QUERY_AXIS = SR_TERRAIN_EDIT_BLOCK_SIZE + 2;
    static constexpr int32_t SR_TERRAIN_DENSITY_QUERY_POINTS = SR_TERRAIN_DENSITY_QUERY_AXIS * SR_TERRAIN_DENSITY_QUERY_AXIS * SR_TERRAIN_DENSITY_QUERY_AXIS;

    /// Результат запроса блока: точки coord * SR_TERRAIN_EDIT_BLOCK_SIZE + v, v в [0, SR_TERRAIN_DENSITY_QUERY_AXIS),
    /// индекс (z * axis + y) * axis + x. Точка d лежит в координатах террейна на (d - 0.5) * voxelSize
    struct TerrainDensityQueryResult {
        SR_MATH_NS::IVector3 block;
        /// Terrain::GetDensityRevision на момент запроса
        uint64_t densityRevision = 0;
        /// плотность с правками; больше isoLevel генератора - грунт
        const float_t* pDensity = nullptr;
        /// правки, вошедшие в pDensity (плотность без правок - разность); nullptr - правок нет
        const float_t* pDensityOffsets = nullptr;
        /// значения дополнительного шейдера, valuesPerPoint подряд на точку; nullptr - его нет
        const float_t* pValues = nullptr;
    };

    /// Асинхронные запросы плотности террейна по блокам на CPU. Считает тот же шейдер плотности, что строит чанки
    /// (TerrainChunkDataMarchingCubesGenerator), на сетке LOD0 с правками. Дополнительный компьют получает те же константы,
    /// что шейдер плотности, и пишет valuesPerPoint float подряд на точку в SSBO values.
    /// Шейдеры и буферы задачи не трогаются, пока она на GPU, поэтому у каждой задачи свои.
    /// @noCopyable
    class TerrainDensityQueries : public SR_UTILS_NS::NonCopyable {
    public:
        ~TerrainDensityQueries() override;

    public:
        void SetValuesShader(const SR_UTILS_NS::Path& path);
        void SetValuesPerPoint(uint32_t count);
        void SetMaxInFlight(uint32_t count);

        SR_NODISCARD bool CanBegin() const;
        SR_NODISCARD bool IsPending(const SR_MATH_NS::IVector3& block) const;
        /// false - генератор террейна не поддерживает запросы или нет свободной задачи
        bool Begin(Terrain& terrain, const SR_MATH_NS::IVector3& block);
        /// Поток сцены. Готовые результаты; данные результата живут только внутри onReady
        void Update(const SR_HTYPES_NS::Function<void(const TerrainDensityQueryResult&)>& onReady);
        /// Дождаться задач в полёте и освободить ресурсы
        void Shutdown();

    private:
        struct QuerySlot {
            SR_GTYPES_NS::ComputeShader::Ptr pDensityShader;
            SR_GTYPES_NS::ComputeShader::Ptr pValuesShader;
            SR_GRAPH_NS::SSBOInstance::Ptr pVoxelsSSBO;
            SR_GRAPH_NS::SSBOInstance::Ptr pOffsetsSSBO;
            SR_GRAPH_NS::SSBOInstance::Ptr pValuesSSBO;

            SR_MATH_NS::IVector3 block;
            uint64_t densityRevision = 0;
            /// Pipeline::BeginAsyncCompute, SR_ID_INVALID - вычисления прошли синхронно
            int32_t computeTask = SR_ID_INVALID;
            SR_HTYPES_NS::FastMemoryArray<float_t> offsets;
            bool hasDensityOffsets = false;
            bool isBusy = false;
            bool isFailed = false;
        };

        SR_NODISCARD bool EnsureSlots(const SR_UTILS_NS::Path& densityShader);
        SR_NODISCARD bool CreateSlot(QuerySlot& slot) const;
        SR_NODISCARD bool HasBusySlots() const;
        SR_NODISCARD QuerySlot* FindFreeSlot() const;
        void ReleaseSlot(QuerySlot& slot);
        void ReadSlot(QuerySlot& slot, const SR_HTYPES_NS::Function<void(const TerrainDensityQueryResult&)>& onReady);

    private:
        SR_UTILS_NS::Path m_valuesShader;
        uint32_t m_valuesPerPoint = 1;
        uint32_t m_maxInFlight = 4;

        /// Шейдеры, число значений на точку и задач, с которыми созданы слоты
        SR_UTILS_NS::Path m_slotsDensityShader;
        SR_UTILS_NS::Path m_slotsValuesShader;
        uint32_t m_slotsValuesPerPoint = 0;
        uint32_t m_slotsCount = 0;

        SR_UTILS_NS::Vector<SR_UTILS_NS::RawPointerHolder<QuerySlot>> m_slots;
        SR_HTYPES_NS::FastMemoryArray<float_t> m_density;
        SR_HTYPES_NS::FastMemoryArray<float_t> m_values;

    };
}

#endif //SR_ENGINE_WORLD_TERRAIN_DENSITY_QUERIES_H

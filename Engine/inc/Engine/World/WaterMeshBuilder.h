//
// Created by Monika on 09.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_MESH_BUILDER_H
#define SR_ENGINE_WORLD_WATER_MESH_BUILDER_H

#include <Engine/stdInclude.h>

#include <Utils/Types/Function.h>

namespace SR_CORE_NS {
    /// Вода точки сетки для построения меша
    struct WaterMeshCell {
        /// заполненность, 255 - полная
        uint8_t fill = 0;
        /// высота поверхности воды точки: расстояние до центра сферы или Y плоского мира
        float_t level = 0.f;
        /// доля клетки под грунтом, 255 - вся
        uint8_t ground = 0;
        /// скорость течения воды точки (м/с) в осях сетки
        SR_MATH_NS::FVector3 flow;
    };

    /// Угол поверхности воды на ребре сетки вдоль оси столбцов. По углам прошлого меша блока вершины нового находят своё
    /// прежнее положение
    struct WaterMeshCorner {
        /// индексы ребра по двум осям поперёк оси столбцов
        uint64_t edge = 0;
        float_t level = 0.f;
        SR_MATH_NS::FVector3 position;
        SR_MATH_NS::FVector3 flow;
    };

    /// Меш воды блока точек сетки террейна (точка d лежит на (d - 0.5) * voxelSize). Вода без опоры снизу падает:
    /// она - столб боковых граней с сечением по заполненности (водопад), остальная - поверхность.
    /// Столбец - точки вдоль оси, ближайшей к "вверх"; каждая точка с водой, над которой воды нет, даёт четырёхугольник
    /// на уровне своей воды. Его углы лежат на рёбрах сетки вдоль оси, на пересечении со сферой (плоскостью) уровня угла;
    /// уровень угла зависит только от ребра и столбцов вокруг него, поэтому у соседних четырёхугольников углы совпадают
    /// точно и меш без щелей. Сухие точки рядом с поверхностью в том же слое, с грунтом в клетке или под ней, получают её
    /// продолжение: у берега край уходит под грунт.
    class WaterMeshBuilder {
    public:
        /// Вода точки (глобальные индексы сетки); false - точки нет
        using CellFunction = SR_HTYPES_NS::Function<bool(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell)>;

        struct Settings {
            SR_MATH_NS::IVector3 blockCoord;
            int32_t blockSize = 16;
            SR_MATH_NS::FVector3 voxelSize = SR_MATH_NS::FVector3(1.f);
            bool isSphere = false;
            SR_MATH_NS::FVector3 sphereCenter;
            /// вершины - относительно этой точки в координатах террейна
            SR_MATH_NS::FVector3 origin;
            /// с меньшей заполненностью точка - не вода
            uint8_t minFill = 1;
        };

    public:
        /// previous - углы прошлого меша блока (GetCorners прошлой постройки с тем же origin)
        void Build(const Settings& settings, const CellFunction& cells, const SR_UTILS_NS::Vector<WaterMeshCorner>& previous);

        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetVertices() const noexcept { return m_vertices; }
        /// Положение вершины в прошлом меше; у вершины, которой там не было, - её положение
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetPreviousVertices() const noexcept { return m_previousVertices; }
        /// Нормали вершин: у поверхности - "вверх", у струи - поперёк него
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetNormals() const noexcept { return m_normals; }
        /// Скорость течения у вершины (м/с), сейчас и в прошлом меше
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetFlows() const noexcept { return m_flows; }
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetPreviousFlows() const noexcept { return m_previousFlows; }
        SR_NODISCARD const SR_UTILS_NS::Vector<uint32_t>& GetIndices() const noexcept { return m_indices; }
        /// Углы поверхности, по ребру и уровню
        SR_NODISCARD SR_UTILS_NS::Vector<WaterMeshCorner>& GetCorners() noexcept { return m_corners; }

    private:
        using Position = SR_MATH_NS::Vector3<double_t>;

        struct Corner {
            SR_MATH_NS::FVector3 position;
            SR_MATH_NS::FVector3 flow;
            SR_MATH_NS::FVector3 previousPosition;
            SR_MATH_NS::FVector3 previousFlow;
        };

        /// Поверхность воды в столбце: слой точки по оси столбцов от начала блока
        struct ColumnSurface {
            int32_t layer = 0;
            float_t level = 0.f;
            SR_MATH_NS::FVector3 flow;
        };

    private:
        SR_NODISCARD Position GetPointPosition(const SR_MATH_NS::IVector3& point) const;
        SR_NODISCARD double_t GetHeight(const Position& position) const;
        SR_NODISCARD SR_MATH_NS::FVector3 GetUp(const Position& position) const;
        /// Точка на прямой через base вдоль оси столбцов на высоте level, относительно origin
        SR_NODISCARD SR_MATH_NS::FVector3 GetPointAtLevel(const Position& base, float_t level) const;
        /// Точка ребра сетки на высоте level, относительно origin; layerPoint - слой, у которого ищется пересечение
        SR_NODISCARD SR_MATH_NS::FVector3 GetEdgePoint(int32_t edgeB, int32_t edgeC, float_t level, const SR_MATH_NS::IVector3& layerPoint) const;

        void AddFace(const std::array<Corner, 4>& corners, const SR_MATH_NS::FVector3& normal);
        void AddQuad(const SR_MATH_NS::IVector3& point, float_t level);
        /// Угол четырёхугольника точки со стороны signB, signC: средний уровень поверхности столбцов вокруг ребра,
        /// связанных перепадами не больше WATER_MESH_SMOOTH_STEP, иначе шум уровней соседних клеток рисуется ступенями
        SR_NODISCARD Corner GetCorner(const SR_MATH_NS::IVector3& point, int32_t signB, int32_t signC, float_t reference);
        void FindPrevious(Corner& corner, uint64_t edge, float_t level) const;
        /// Столб падающей воды клетки: боковые грани со стороной сечения по её заполненности, к воде рядом - до границы клетки
        void AddFallingColumn(const SR_MATH_NS::IVector3& point, const WaterMeshCell& cell);

        SR_NODISCARD bool IsWater(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) const;
        /// Под водой точки нет опоры: клетка ниже не заполнена водой и грунтом
        SR_NODISCARD bool IsFalling(const SR_MATH_NS::IVector3& point) const;
        /// Падающая вода точки - часть струи: под ней воздух или над ней вода, а не одиночная капля над водой
        SR_NODISCARD bool IsStream(const SR_MATH_NS::IVector3& point, const WaterMeshCell& cell) const;
        /// Вода точки лежит на опоре, и над ней нет воды, кроме падающей в неё струи
        SR_NODISCARD bool IsSurface(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) const;

        /// Поверхности воды в столбцах блока и рамки в один столбец вокруг него
        void CollectColumnSurfaces();
        /// Поверхность в столбце point у его слоя, ближайшая по уровню к reference
        SR_NODISCARD bool FindSurface(const SR_MATH_NS::IVector3& point, float_t reference, float_t& level, SR_MATH_NS::FVector3& flow) const;

    private:
        Settings m_settings;
        const CellFunction* m_pCells = nullptr;
        const SR_UTILS_NS::Vector<WaterMeshCorner>* m_pPrevious = nullptr;
        int32_t m_axis = 1;
        int32_t m_upSign = 1;
        SR_MATH_NS::IVector3 m_upOffset;
        SR_MATH_NS::IVector3 m_blockOrigin;
        float_t m_halfVoxel = 0.5f;
        Position m_origin;
        Position m_center;

        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_vertices;
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_previousVertices;
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_normals;
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_flows;
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_previousFlows;
        SR_UTILS_NS::Vector<uint32_t> m_indices;
        SR_UTILS_NS::Vector<WaterMeshCorner> m_corners;
        /// у точки блока уже есть четырёхугольник
        SR_UTILS_NS::Vector<uint8_t> m_hasQuad;
        /// точки поверхности воды блока (не продолжения) и их уровни
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_surfacePoints;
        SR_UTILS_NS::Vector<float_t> m_surfaceLevels;
        /// Поверхности столбцов подряд; столбец i - [m_columnStarts[i], m_columnStarts[i + 1])
        SR_UTILS_NS::Vector<ColumnSurface> m_columnSurfaces;
        SR_UTILS_NS::Vector<uint32_t> m_columnStarts;

    };
}

#endif //SR_ENGINE_WORLD_WATER_MESH_BUILDER_H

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

    /// Место, где струя падающей воды бьёт в воду или грунт под ней
    struct WaterMeshSplash {
        /// у постройки - относительно Settings::origin, у WaterMeshes - в координатах террейна
        SR_MATH_NS::FVector3 position;
        /// сечение струи - доля клетки, 0..1
        float_t strength = 0.f;
        /// накопленная дробная часть излучения частиц
        float_t pending = 0.f;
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

    /// Меш воды блока точек сетки террейна (точка d лежит на (d - 0.5) * voxelSize).
    /// Столбец - точки вдоль оси, ближайшей к "вверх". Вода столбца между грунтом снизу и грунтом сверху (потолком)
    /// рисуется осевшей: одна поверхность на уровне верх грунта + вода над ним, лежащая на полных клетках, поэтому
    /// падающая вода и пустоты внутри поднятой давлением массы не дают своих слоёв. Четырёхугольник поверхности стоит в клетке её уровня.
    /// Его углы лежат на рёбрах сетки вдоль оси, на пересечении со сферой (плоскостью) уровня угла; уровень угла зависит
    /// только от ребра и столбцов вокруг него, поэтому у соседних четырёхугольников углы совпадают точно и меш без щелей.
    /// Сухой столбец, грунт которого ниже сплошной вбок воды соседа (склон горба воды), получает четырёхугольник на своём
    /// грунте: склон доходит до земли. Сухие точки рядом с поверхностью в том же слое, с грунтом в клетке или под ней,
    /// получают её продолжение: у берега край уходит под грунт.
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
        /// Нормали вершин - "вверх"
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetNormals() const noexcept { return m_normals; }
        /// Скорость течения у вершины (м/с), сейчас и в прошлом меше
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetFlows() const noexcept { return m_flows; }
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetPreviousFlows() const noexcept { return m_previousFlows; }
        SR_NODISCARD const SR_UTILS_NS::Vector<uint32_t>& GetIndices() const noexcept { return m_indices; }
        /// Углы поверхности, по ребру и уровню
        SR_NODISCARD SR_UTILS_NS::Vector<WaterMeshCorner>& GetCorners() noexcept { return m_corners; }
        /// Места удара падающей воды о воду или грунт
        SR_NODISCARD const SR_UTILS_NS::Vector<WaterMeshSplash>& GetSplashes() const noexcept { return m_splashes; }

    private:
        using Position = SR_MATH_NS::Vector3<double_t>;

        struct Corner {
            SR_MATH_NS::FVector3 position;
            SR_MATH_NS::FVector3 flow;
            SR_MATH_NS::FVector3 previousPosition;
            SR_MATH_NS::FVector3 previousFlow;
        };

        /// Поверхность столбца между грунтом снизу и потолком: слой её клетки по оси столбцов от начала блока
        struct ColumnSurface {
            int32_t layer = 0;
            /// у воды - уровень осевшей воды, у сухого - верх грунта
            float_t level = 0.f;
            /// у воды - верх грунта под ней, у сухого - level
            float_t bottom = 0.f;
            SR_MATH_NS::FVector3 flow;
            bool isWater = false;
        };

    private:
        SR_NODISCARD Position GetPointPosition(const SR_MATH_NS::IVector3& point) const;
        SR_NODISCARD double_t GetHeight(const Position& position) const;
        SR_NODISCARD SR_MATH_NS::FVector3 GetUp(const Position& position) const;
        /// Точка на прямой через base вдоль оси столбцов на высоте level, относительно origin
        SR_NODISCARD SR_MATH_NS::FVector3 GetPointAtLevel(const Position& base, float_t level) const;
        /// Точка ребра сетки на высоте level, относительно origin; layerPoint - слой, у которого ищется пересечение
        SR_NODISCARD SR_MATH_NS::FVector3 GetEdgePoint(int32_t edgeB, int32_t edgeC, float_t level, const SR_MATH_NS::IVector3& layerPoint) const;
        /// Точка блока или рамки: столбец (b, c) поперёк оси столбцов и слой вдоль неё, от начала блока
        SR_NODISCARD SR_MATH_NS::IVector3 GetColumnPoint(int32_t b, int32_t c, int32_t layer) const;

        void AddFace(const std::array<Corner, 4>& corners, const SR_MATH_NS::FVector3& normal);
        void AddQuad(const SR_MATH_NS::IVector3& point, float_t level);
        /// Угол четырёхугольника точки со стороны signB, signC: средний уровень поверхностей столбцов вокруг ребра,
        /// связанных с ближайшей к reference (IsConnected), иначе шум уровней соседних клеток рисуется ступенями
        SR_NODISCARD Corner GetCorner(const SR_MATH_NS::IVector3& point, int32_t signB, int32_t signC, float_t reference);
        void FindPrevious(Corner& corner, uint64_t edge, float_t level) const;
        /// Поверхности соседних столбцов у одного ребра сглаживаются в один уровень: higher - с большим уровнем
        SR_NODISCARD bool IsConnected(const ColumnSurface& lower, const ColumnSurface& higher) const;

        SR_NODISCARD bool IsWater(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) const;
        /// Под водой точки нет опоры: клетка ниже не заполнена водой и грунтом
        SR_NODISCARD bool IsFalling(const SR_MATH_NS::IVector3& point) const;
        /// Вода или грунт точки - опора: под ней столб воды до грунта
        SR_NODISCARD bool IsResting(const SR_MATH_NS::IVector3& point) const;
        /// Места, где падающая вода блока бьёт в опору
        void CollectSplashes();

        /// Поверхности столбцов блока и рамки в один столбец вокруг него
        void CollectColumnSurfaces();
        /// Поверхность в столбце point у его слоя, ближайшая по уровню к reference; nullptr - её нет
        SR_NODISCARD const ColumnSurface* FindSurface(const SR_MATH_NS::IVector3& point, float_t reference) const;
        /// Поверхности столбца (b, c) блока или рамки
        SR_NODISCARD const ColumnSurface* GetColumnBegin(int32_t b, int32_t c) const;
        SR_NODISCARD const ColumnSurface* GetColumnEnd(int32_t b, int32_t c) const;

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
        SR_UTILS_NS::Vector<WaterMeshSplash> m_splashes;
        /// у точки блока уже есть четырёхугольник
        SR_UTILS_NS::Vector<uint8_t> m_hasQuad;
        /// точки поверхности воды блока (не продолжения) и их уровни
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_surfacePoints;
        SR_UTILS_NS::Vector<float_t> m_surfaceLevels;
        /// Поверхности столбцов подряд, по слою; столбец i - [m_columnStarts[i], m_columnStarts[i + 1])
        SR_UTILS_NS::Vector<ColumnSurface> m_columnSurfaces;
        SR_UTILS_NS::Vector<uint32_t> m_columnStarts;

    };
}

#endif //SR_ENGINE_WORLD_WATER_MESH_BUILDER_H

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
    };

    /// Меш воды блока точек сетки террейна (точка d лежит на (d - 0.5) * voxelSize). Вода без опоры снизу падает:
    /// она - столб боковых граней с сечением по заполненности (водопад), остальная - поверхность.
    /// Столбец - точки вдоль оси, ближайшей к "вверх"; каждая точка с водой, над которой воды нет, даёт четырёхугольник
    /// на уровне своей воды. Его углы - пересечения рёбер сетки вдоль оси со сферой (плоскостью) уровня: у соседей с одним
    /// уровнем углы совпадают при любом наклоне сетки к "вверх". Сухие точки рядом с поверхностью в том же слое, с грунтом
    /// в клетке или под ней, получают её продолжение: у берега край уходит под грунт.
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
        void Build(const Settings& settings, const CellFunction& cells);

        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetVertices() const noexcept { return m_vertices; }
        /// Нормали вершин: у поверхности - "вверх", у струи - поперёк него
        SR_NODISCARD const SR_UTILS_NS::Vector<SR_MATH_NS::FVector3>& GetNormals() const noexcept { return m_normals; }
        SR_NODISCARD const SR_UTILS_NS::Vector<uint32_t>& GetIndices() const noexcept { return m_indices; }

    private:
        SR_NODISCARD SR_MATH_NS::FVector3 GetPointPosition(const SR_MATH_NS::IVector3& point) const;
        SR_NODISCARD float_t GetHeight(const SR_MATH_NS::FVector3& position) const;
        /// Точка на ребре сетки через base вдоль оси столбцов на высоте level
        SR_NODISCARD SR_MATH_NS::FVector3 GetCornerAtLevel(const SR_MATH_NS::FVector3& base, float_t level) const;
        SR_NODISCARD SR_MATH_NS::FVector3 GetUp(const SR_MATH_NS::FVector3& position) const;
        void AddFace(const std::array<SR_MATH_NS::FVector3, 4>& corners, const SR_MATH_NS::FVector3& normal);
        void AddQuad(const SR_MATH_NS::IVector3& point, float_t level);
        /// Столб падающей воды клетки: боковые грани со стороной сечения по её заполненности, к воде рядом - до границы клетки
        void AddFallingColumn(const SR_MATH_NS::IVector3& point, const WaterMeshCell& cell);
        SR_NODISCARD bool IsWater(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) const;
        /// Под водой точки нет опоры: клетка ниже не заполнена водой и грунтом
        SR_NODISCARD bool IsFalling(const SR_MATH_NS::IVector3& point) const;
        /// Падающая вода точки - часть струи: под ней воздух или над ней вода, а не одиночная капля над водой
        SR_NODISCARD bool IsStream(const SR_MATH_NS::IVector3& point, const WaterMeshCell& cell) const;
        /// Вода точки лежит на опоре, и над ней нет воды, кроме падающей в неё струи
        SR_NODISCARD bool IsSurface(const SR_MATH_NS::IVector3& point, WaterMeshCell& cell) const;
        /// Уровень поверхности воды в столбце point у слоя point (на слой выше или ниже - при наклоне сетки), близкий к level
        SR_NODISCARD bool FindSurfaceLevel(const SR_MATH_NS::IVector3& point, float_t level, float_t& result) const;
        /// Высота угла: средний уровень поверхности четырёх столбцов вокруг ребра сетки, иначе шум уровней соседних
        /// клеток рисуется ступенями
        SR_NODISCARD float_t GetCornerLevel(const SR_MATH_NS::IVector3& point, const SR_MATH_NS::IVector3& offsetB, const SR_MATH_NS::IVector3& offsetC, float_t level) const;

    private:
        Settings m_settings;
        const CellFunction* m_pCells = nullptr;
        int32_t m_axis = 1;
        int32_t m_upSign = 1;
        SR_MATH_NS::FVector3 m_axisDirection;
        SR_MATH_NS::IVector3 m_upOffset;
        float_t m_halfVoxel = 0.5f;

        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_vertices;
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_normals;
        SR_UTILS_NS::Vector<uint32_t> m_indices;
        /// у точки блока уже есть четырёхугольник
        SR_UTILS_NS::Vector<uint8_t> m_hasQuad;
        /// точки поверхности воды блока (не продолжения) и их уровни
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_surfacePoints;
        SR_UTILS_NS::Vector<float_t> m_surfaceLevels;

    };
}

#endif //SR_ENGINE_WORLD_WATER_MESH_BUILDER_H

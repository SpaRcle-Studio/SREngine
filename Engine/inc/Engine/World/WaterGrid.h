//
// Created by Monika on 10.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_GRID_H
#define SR_ENGINE_WORLD_WATER_GRID_H

#include <Engine/World/WaterBlock.h>

/// Сетка воды - точки сетки LOD0 террейна: точка d лежит в координатах террейна на (d - 0.5) * voxelSize
namespace SR_CORE_NS::WaterGrid {
    /// Соседи точки через грани: +x, -x, +y, -y, +z, -z
    extern const std::array<SR_MATH_NS::IVector3, 6> DIRECTIONS;

    SR_NODISCARD int32_t FloorDiv(int32_t value, int32_t divisor);
    SR_NODISCARD int32_t BlockIndex(int32_t x, int32_t y, int32_t z);
    SR_NODISCARD int32_t Chebyshev(const SR_MATH_NS::IVector3& offset);
    SR_NODISCARD float_t AxisValue(const SR_MATH_NS::FVector3& vector, int32_t axis);

    /// Верх грунта в клетке точки по плотности - глубине под грунтом в вокселях от isoLevel (WaterBlock::ground)
    SR_NODISCARD uint8_t QuantizeGround(float_t density, float_t isoLevel, float_t voxelHeight);
    /// Высота верха грунта в клетке над точкой высотой height
    SR_NODISCARD float_t GroundTop(uint8_t ground, float_t height, float_t voxelHeight);
    /// Доля клетки высотой в воксель (точка - её центр) между грунтом и поверхностью воды на глубине depth над точкой (м).
    /// На мелководье центр клетки бывает в грунте, а вода в ней есть
    SR_NODISCARD uint8_t CellFill(uint8_t ground, float_t depth, float_t voxelHeight);

    /// Высота точки в координатах террейна: на сфере - расстояние до центра, как радиус уровня в шейдере поверхности
    SR_NODISCARD float_t Height(const Terrain& terrain, const SR_MATH_NS::FVector3& local);
    SR_NODISCARD SR_MATH_NS::FVector3 GetVoxelSize(const Terrain& terrain);
    SR_NODISCARD float_t GetVoxelHeight(const Terrain& terrain);

    SR_NODISCARD SR_MATH_NS::IVector3 GetBlockOf(const SR_MATH_NS::IVector3& point);
    /// Точка сетки, ближайшая к точке в координатах террейна
    SR_NODISCARD SR_MATH_NS::IVector3 GetNearestPoint(const Terrain& terrain, const SR_MATH_NS::FVector3& localPosition);
    SR_NODISCARD SR_MATH_NS::FVector3 GetPointPosition(const Terrain& terrain, const SR_MATH_NS::IVector3& point);
    /// Блок пересекает оболочку террейна: вне её блоки не запрашиваются
    SR_NODISCARD bool IsBlockInTerrain(const Terrain& terrain, const SR_MATH_NS::IVector3& coord);
}

#endif //SR_ENGINE_WORLD_WATER_GRID_H

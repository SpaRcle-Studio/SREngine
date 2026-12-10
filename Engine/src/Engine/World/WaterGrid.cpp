//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterGrid.h>

namespace SR_CORE_NS::WaterGrid {
    const std::array<SR_MATH_NS::IVector3, 6> DIRECTIONS = {
        SR_MATH_NS::IVector3(1, 0, 0), SR_MATH_NS::IVector3(-1, 0, 0),
        SR_MATH_NS::IVector3(0, 1, 0), SR_MATH_NS::IVector3(0, -1, 0),
        SR_MATH_NS::IVector3(0, 0, 1), SR_MATH_NS::IVector3(0, 0, -1)
    };

    int32_t FloorDiv(int32_t value, int32_t divisor) {
        return value >= 0 ? value / divisor : (value - divisor + 1) / divisor;
    }

    int32_t BlockIndex(int32_t x, int32_t y, int32_t z) {
        return (z * WaterBlock::SIZE + y) * WaterBlock::SIZE + x;
    }

    int32_t Chebyshev(const SR_MATH_NS::IVector3& offset) {
        return std::max({ std::abs(offset.x), std::abs(offset.y), std::abs(offset.z) });
    }

    float_t AxisValue(const SR_MATH_NS::FVector3& vector, int32_t axis) {
        return axis == 0 ? vector.x : (axis == 1 ? vector.y : vector.z);
    }

    uint8_t QuantizeGround(float_t density, float_t isoLevel, float_t voxelHeight) {
        const float_t groundTop = (density - isoLevel) * voxelHeight;
        return static_cast<uint8_t>(std::clamp(groundTop / voxelHeight + 0.5f, 0.f, 1.f) * 255.f + 0.5f);
    }

    float_t GroundTop(uint8_t ground, float_t height, float_t voxelHeight) {
        return height + (static_cast<float_t>(ground) / 255.f - 0.5f) * voxelHeight;
    }

    uint8_t CellFill(uint8_t ground, float_t depth, float_t voxelHeight) {
        const float_t waterTop = std::min(depth, voxelHeight * 0.5f);
        const float_t waterBottom = (static_cast<float_t>(ground) / 255.f - 0.5f) * voxelHeight;
        const float_t fill = std::clamp((waterTop - waterBottom) / voxelHeight, 0.f, 1.f);
        return static_cast<uint8_t>(fill * 255.f + 0.5f);
    }

    float_t Height(const Terrain& terrain, const SR_MATH_NS::FVector3& local) {
        if (terrain.GetShape() == TerrainShape::Sphere) {
            return (local - terrain.GetSphereCenter()).Length();
        }
        return local.y;
    }

    SR_MATH_NS::FVector3 GetVoxelSize(const Terrain& terrain) {
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        return pChunkGenerator ? pChunkGenerator->GetVoxelSize() : SR_MATH_NS::FVector3(1.f);
    }

    float_t GetVoxelHeight(const Terrain& terrain) {
        return std::max(GetVoxelSize(terrain).y, 0.001f);
    }

    SR_MATH_NS::IVector3 GetBlockOf(const SR_MATH_NS::IVector3& point) {
        return SR_MATH_NS::IVector3(
            FloorDiv(point.x, WaterBlock::SIZE),
            FloorDiv(point.y, WaterBlock::SIZE),
            FloorDiv(point.z, WaterBlock::SIZE)
        );
    }

    SR_MATH_NS::IVector3 GetNearestPoint(const Terrain& terrain, const SR_MATH_NS::FVector3& localPosition) {
        const SR_MATH_NS::FVector3 voxelSize = GetVoxelSize(terrain);
        return SR_MATH_NS::IVector3(
            static_cast<int32_t>(std::floor(localPosition.x / voxelSize.x + 1.f)),
            static_cast<int32_t>(std::floor(localPosition.y / voxelSize.y + 1.f)),
            static_cast<int32_t>(std::floor(localPosition.z / voxelSize.z + 1.f))
        );
    }

    SR_MATH_NS::FVector3 GetPointPosition(const Terrain& terrain, const SR_MATH_NS::IVector3& point) {
        const SR_MATH_NS::FVector3 voxelSize = GetVoxelSize(terrain);
        return SR_MATH_NS::FVector3(
            (static_cast<float_t>(point.x) - 0.5f) * voxelSize.x,
            (static_cast<float_t>(point.y) - 0.5f) * voxelSize.y,
            (static_cast<float_t>(point.z) - 0.5f) * voxelSize.z
        );
    }

    bool IsBlockInTerrain(const Terrain& terrain, const SR_MATH_NS::IVector3& coord) {
        return terrain.IsVolumeIntersects(SR_MATH_NS::AABB(
            GetPointPosition(terrain, coord * WaterBlock::SIZE),
            GetPointPosition(terrain, coord * WaterBlock::SIZE + SR_MATH_NS::IVector3(WaterBlock::SIZE))
        ));
    }
}

//
// Created by Monika on 12.12.2026.
//

#include <Engine/World/TerrainMaterials.h>

#include <Codegen/TerrainMaterials.generated.hpp>

namespace SR_CORE_NS {
    float_t TerrainMaterialSample::GetWeight(uint32_t id) const noexcept {
        for (uint64_t i = 0; i < ids.size(); ++i) {
            if (ids[i] == id) {
                return weights[i];
            }
        }
        return 0.f;
    }

    void TerrainMaterialSample::Assign(const std::array<float_t, SR_TERRAIN_MATERIAL_COUNT>& accumulated) {
        ids.clear();
        weights.clear();

        float_t total = 0.f;
        for (uint32_t id = 0; id < SR_TERRAIN_MATERIAL_NONE; ++id) {
            if (accumulated[id] > 0.f) {
                total += accumulated[id];
            }
        }

        if (total <= 0.f) {
            return;
        }

        for (uint32_t id = 0; id < SR_TERRAIN_MATERIAL_NONE; ++id) {
            if (accumulated[id] <= 0.f) {
                continue;
            }

            const float_t weight = accumulated[id] / total;

            uint64_t position = weights.size();
            while (position > 0 && weights[position - 1] < weight) {
                --position;
            }

            ids.insert(ids.begin() + static_cast<int64_t>(position), id);
            weights.insert(weights.begin() + static_cast<int64_t>(position), weight);
        }
    }
}

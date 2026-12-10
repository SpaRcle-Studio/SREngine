//
// Created by Monika on 10.12.2026.
//

#include <Engine/World/WaterLakes.h>

namespace SR_CORE_NS {
    /// Глубина кривой объёма (в слоях): ниже вода водоёма не считается
    static constexpr int32_t WATER_LAKE_MAX_LAYERS = 1280;
    /// Блоков в обмере одного водоёма не больше: обход, ушедший по затопленным пещерам, не бесконечен
    static constexpr uint64_t WATER_LAKE_MAX_SURVEY_BLOCKS = 4096;

    static const std::array<SR_MATH_NS::IVector3, 6> WATER_LAKE_DIRECTIONS = {
        SR_MATH_NS::IVector3(1, 0, 0), SR_MATH_NS::IVector3(-1, 0, 0),
        SR_MATH_NS::IVector3(0, 1, 0), SR_MATH_NS::IVector3(0, -1, 0),
        SR_MATH_NS::IVector3(0, 0, 1), SR_MATH_NS::IVector3(0, 0, -1)
    };

    WaterLake& WaterLakes::Touch(uint32_t id, const SR_MATH_NS::IVector3& seed) {
        auto&& pIt = m_lakes.find(id);
        if (pIt != m_lakes.end()) {
            return pIt->second;
        }

        auto&& lake = m_lakes[id];
        lake.id = id;
        lake.surveyQueue.emplace_back(seed);
        lake.surveyVisited.insert(seed);
        return lake;
    }

    WaterLake* WaterLakes::Find(uint32_t id) {
        auto&& pIt = m_lakes.find(id);
        return pIt == m_lakes.end() ? nullptr : &pIt->second;
    }

    const WaterLake* WaterLakes::Find(uint32_t id) const {
        auto&& pIt = m_lakes.find(id);
        return pIt == m_lakes.end() ? nullptr : &pIt->second;
    }

    void WaterLakes::Clear() {
        m_lakes.clear();
    }

    void WaterLakes::AddExchange(WaterLake& lake, double_t volume) {
        lake.removed = std::max(lake.removed - volume, 0.0);
        UpdateDrop(lake);
    }

    void WaterLakes::AddSurveyCell(WaterLake& lake, float_t groundTop, float_t cellTop, float_t area) const {
        const double_t top = std::min(static_cast<double_t>(cellTop), static_cast<double_t>(lake.level));
        const double_t bottom = static_cast<double_t>(groundTop);
        if (top <= bottom) {
            return;
        }

        /// Слой k - [level - (k + 1) * layer, level - k * layer]
        const double_t layer = static_cast<double_t>(SR_WATER_LAKE_LAYER);
        const double_t fromTop = static_cast<double_t>(lake.level) - top;
        const double_t fromBottom = static_cast<double_t>(lake.level) - bottom;

        const int32_t first = static_cast<int32_t>(std::floor(fromTop / layer));
        const int32_t last = std::min(static_cast<int32_t>(std::floor(fromBottom / layer)), WATER_LAKE_MAX_LAYERS - 1);
        if (first > last) {
            return;
        }

        if (lake.layers.size() <= static_cast<uint64_t>(last)) {
            lake.layers.resize(static_cast<uint64_t>(last) + 1, 0.0);
        }

        for (int32_t k = first; k <= last; ++k) {
            const double_t layerTop = static_cast<double_t>(k) * layer;
            const double_t overlap = std::min(fromBottom, layerTop + layer) - std::max(fromTop, layerTop);
            if (overlap > 0.0) {
                lake.layers[static_cast<uint64_t>(k)] += overlap * static_cast<double_t>(area);
            }
        }
    }

    void WaterLakes::FinishSurveyBlock(WaterLake& lake, const SR_MATH_NS::IVector3& coord, bool hasWater) {
        lake.surveyRequested.erase(coord);

        if (hasWater && lake.surveyVisited.size() < WATER_LAKE_MAX_SURVEY_BLOCKS) {
            for (auto&& direction : WATER_LAKE_DIRECTIONS) {
                const SR_MATH_NS::IVector3 neighbour = coord + direction;
                if (lake.surveyVisited.insert(neighbour).second) {
                    lake.surveyQueue.emplace_back(neighbour);
                }
            }
        }

        UpdateSurveyed(lake);
    }

    void WaterLakes::UpdateSurveyed(WaterLake& lake) const {
        if (lake.isSurveyed || !lake.surveyQueue.empty() || !lake.surveyRequested.empty()) {
            return;
        }

        lake.isSurveyed = true;
        UpdateDrop(lake);
    }

    void WaterLakes::UpdateDrop(WaterLake& lake) const {
        if (!lake.isSurveyed) {
            return;
        }

        double_t remaining = lake.removed;
        const double_t layer = static_cast<double_t>(SR_WATER_LAKE_LAYER);
        double_t drop = 0.0;

        for (auto&& volume : lake.layers) {
            if (remaining <= volume) {
                drop += volume > 0.0 ? layer * remaining / volume : 0.0;
                remaining = 0.0;
                break;
            }
            remaining -= volume;
            drop += layer;
        }

        lake.drop = static_cast<float_t>(drop);
    }
}

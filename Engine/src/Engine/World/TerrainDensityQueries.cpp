//
// Created by Monika on 08.12.2026.
//

#include <Engine/World/TerrainDensityQueries.h>
#include <Engine/World/TerrainChunkDataMarchingCubesGenerator.h>

#include <Graphics/Pipeline/Pipeline.h>

namespace SR_CORE_NS {
    TerrainDensityQueries::~TerrainDensityQueries() {
        Shutdown();
    }

    void TerrainDensityQueries::SetValuesShader(const SR_UTILS_NS::Path& path) {
        m_valuesShader = path;
    }

    void TerrainDensityQueries::SetValuesPerPoint(uint32_t count) {
        m_valuesPerPoint = std::max<uint32_t>(count, 1);
    }

    void TerrainDensityQueries::SetMaxInFlight(uint32_t count) {
        m_maxInFlight = std::clamp<uint32_t>(count, 1, 16);
    }

    bool TerrainDensityQueries::HasBusySlots() const {
        for (auto&& pSlot : m_slots) {
            if (pSlot->isBusy) {
                return true;
            }
        }
        return false;
    }

    TerrainDensityQueries::QuerySlot* TerrainDensityQueries::FindFreeSlot() const {
        for (auto&& pSlot : m_slots) {
            if (!pSlot->isBusy) {
                return pSlot.Get();
            }
        }
        return nullptr;
    }

    bool TerrainDensityQueries::CanBegin() const {
        if (m_slots.empty()) {
            return true;
        }
        return FindFreeSlot() != nullptr;
    }

    bool TerrainDensityQueries::IsPending(const SR_MATH_NS::IVector3& block) const {
        for (auto&& pSlot : m_slots) {
            if (pSlot->isBusy && pSlot->block == block) {
                return true;
            }
        }
        return false;
    }

    bool TerrainDensityQueries::EnsureSlots(const SR_UTILS_NS::Path& densityShader) {
        const bool isOutdated = m_slotsDensityShader != densityShader || m_slotsValuesShader != m_valuesShader ||
            m_slotsValuesPerPoint != m_valuesPerPoint || m_slotsCount != m_maxInFlight;
        if (!isOutdated && !m_slots.empty()) {
            return true;
        }

        /// Буферы и дескрипторы задачи в полёте пересоздавать нельзя: новые слоты - когда все задачи завершатся
        if (HasBusySlots()) {
            return false;
        }

        m_slots.clear();
        m_slotsDensityShader = densityShader;
        m_slotsValuesShader = m_valuesShader;
        m_slotsValuesPerPoint = m_valuesPerPoint;
        m_slotsCount = m_maxInFlight;

        for (uint32_t i = 0; i < m_slotsCount; ++i) {
            m_slots.emplace_back(new QuerySlot());
            if (!CreateSlot(*m_slots.back().Get())) {
                SR_ERROR("TerrainDensityQueries::EnsureSlots() : failed to create query resources! Density shader: \"{}\", values shader: \"{}\"",
                    m_slotsDensityShader.ToStringView(), m_slotsValuesShader.ToStringView());
                m_slots.clear();
                return false;
            }
        }

        return true;
    }

    bool TerrainDensityQueries::CreateSlot(QuerySlot& slot) const {
        SR_TRACY_ZONE;

        slot.pDensityShader = SR_GTYPES_NS::ComputeShader::Load(m_slotsDensityShader);
        if (!slot.pDensityShader) {
            return false;
        }

        if (!m_slotsValuesShader.empty()) {
            slot.pValuesShader = SR_GTYPES_NS::ComputeShader::Load(m_slotsValuesShader);
            if (!slot.pValuesShader) {
                return false;
            }
        }

        const uint64_t count = SR_TERRAIN_DENSITY_QUERY_POINTS;
        slot.pVoxelsSSBO = SR_GRAPH_NS::SSBOInstance::Create<TerrainMarchingCubesVoxel>(count, SR_GRAPH_NS::SSBOUsage::GPUToCPU, "voxels");
        slot.pOffsetsSSBO = SR_GRAPH_NS::SSBOInstance::Create<float_t>(count, SR_GRAPH_NS::SSBOUsage::CPUToGPU, "densityOffsets");
        if (slot.pValuesShader) {
            slot.pValuesSSBO = SR_GRAPH_NS::SSBOInstance::Create<float_t>(count * m_slotsValuesPerPoint, SR_GRAPH_NS::SSBOUsage::GPUToCPU, "values");
        }

        return slot.pVoxelsSSBO && slot.pOffsetsSSBO && (!slot.pValuesShader || slot.pValuesSSBO);
    }

    bool TerrainDensityQueries::Begin(Terrain& terrain, const SR_MATH_NS::IVector3& block) {
        SR_TRACY_ZONE;

        auto&& pGenerator = dynamic_cast<TerrainChunkDataMarchingCubesGenerator*>(terrain.GetChunkDataGenerator());
        if (!pGenerator) {
            return false;
        }

        if (!EnsureSlots(pGenerator->GetDensityShaderPath())) {
            return false;
        }

        QuerySlot* pSlot = FindFreeSlot();
        if (!pSlot) {
            return false;
        }

        constexpr int32_t axis = SR_TERRAIN_DENSITY_QUERY_AXIS;
        const SR_MATH_NS::IVector3 origin = block * SR_TERRAIN_EDIT_BLOCK_SIZE;

        bool hasDensityOffsets = false;
        if (terrain.HasDensityOffsets(origin, origin + SR_MATH_NS::IVector3(axis - 1))) {
            pSlot->offsets.resize(SR_TERRAIN_DENSITY_QUERY_POINTS);
            hasDensityOffsets = terrain.CollectDensityOffsets(origin, 1, axis, pSlot->offsets.data());
            if (hasDensityOffsets) {
                pSlot->pOffsetsSSBO->UpdateSSBO(pSlot->offsets.data(), SR_TERRAIN_DENSITY_QUERY_POINTS * sizeof(float_t));
            }
        }
        pSlot->hasDensityOffsets = hasDensityOffsets;

        pSlot->block = block;
        pSlot->densityRevision = terrain.GetDensityRevision();
        pSlot->isBusy = true;
        pSlot->isFailed = false;

        /// Сетка шейдера плотности: точка вокселя v - chunkCoord * (axis - 2) + 1 + (v - 1) * lodScale = block * 16 + v
        const uint32_t groups = (axis + 7) / 8;

        auto&& pPipeline = pSlot->pDensityShader->GetPipeline();
        pSlot->computeTask = pPipeline->BeginAsyncCompute();
        const bool isAsync = pSlot->computeTask != SR_ID_INVALID;

        if (pSlot->pDensityShader->BeginCompute()) {
            pSlot->pVoxelsSSBO->Bind();
            pSlot->pOffsetsSSBO->Bind();
            pGenerator->SetDensityConstants(terrain, *pSlot->pDensityShader->GetShader(), block, axis, 1, hasDensityOffsets);
            pSlot->pDensityShader->Dispatch(groups, groups, groups);
            pSlot->pDensityShader->EndCompute();
        }
        else {
            pSlot->isFailed = true;
        }

        if (pSlot->pValuesShader) {
            if (pSlot->pValuesShader->BeginCompute()) {
                pSlot->pValuesSSBO->Bind();
                pGenerator->SetDensityConstants(terrain, *pSlot->pValuesShader->GetShader(), block, axis, 1, false);
                pSlot->pValuesShader->Dispatch(groups, groups, groups);
                pSlot->pValuesShader->EndCompute();
            }
            else {
                pSlot->isFailed = true;
            }
        }

        if (isAsync && !pPipeline->SubmitAsyncCompute()) {
            pSlot->isFailed = true;
        }

        return true;
    }

    void TerrainDensityQueries::Update(const SR_HTYPES_NS::Function<void(const TerrainDensityQueryResult&)>& onReady) {
        SR_TRACY_ZONE;

        for (auto&& pSlot : m_slots) {
            if (!pSlot->isBusy) {
                continue;
            }

            if (pSlot->computeTask != SR_ID_INVALID && !pSlot->pDensityShader->GetPipeline()->IsAsyncComputeComplete(pSlot->computeTask)) {
                continue;
            }

            if (!pSlot->isFailed) {
                ReadSlot(*pSlot, onReady);
            }

            ReleaseSlot(*pSlot);
        }
    }

    void TerrainDensityQueries::ReadSlot(QuerySlot& slot, const SR_HTYPES_NS::Function<void(const TerrainDensityQueryResult&)>& onReady) {
        SR_TRACY_ZONE;

        auto&& pVoxels = static_cast<const TerrainMarchingCubesVoxel*>(slot.pVoxelsSSBO->MapData());
        if (!pVoxels) {
            return;
        }

        m_density.resize(SR_TERRAIN_DENSITY_QUERY_POINTS);
        for (int32_t i = 0; i < SR_TERRAIN_DENSITY_QUERY_POINTS; ++i) {
            m_density[i] = pVoxels[i].density;
        }
        slot.pVoxelsSSBO->UnMap();

        TerrainDensityQueryResult result;
        result.block = slot.block;
        result.densityRevision = slot.densityRevision;
        result.pDensity = m_density.data();
        result.pDensityOffsets = slot.hasDensityOffsets ? slot.offsets.data() : nullptr;

        if (slot.pValuesSSBO) {
            auto&& pValues = static_cast<const float_t*>(slot.pValuesSSBO->MapData());
            if (!pValues) {
                return;
            }

            const uint64_t valuesCount = static_cast<uint64_t>(SR_TERRAIN_DENSITY_QUERY_POINTS) * m_slotsValuesPerPoint;
            m_values.resize(valuesCount);
            std::memcpy(m_values.data(), pValues, valuesCount * sizeof(float_t));
            slot.pValuesSSBO->UnMap();
            result.pValues = m_values.data();
        }

        onReady(result);
    }

    void TerrainDensityQueries::ReleaseSlot(QuerySlot& slot) {
        if (slot.computeTask != SR_ID_INVALID) {
            slot.pDensityShader->GetPipeline()->ReleaseAsyncCompute(slot.computeTask);
            slot.computeTask = SR_ID_INVALID;
        }

        slot.isBusy = false;
        slot.isFailed = false;
    }

    void TerrainDensityQueries::Shutdown() {
        SR_TRACY_ZONE;

        for (auto&& pSlot : m_slots) {
            if (!pSlot->isBusy) {
                continue;
            }

            if (pSlot->computeTask != SR_ID_INVALID) {
                pSlot->pDensityShader->GetPipeline()->WaitAsyncCompute(pSlot->computeTask);
            }

            ReleaseSlot(*pSlot);
        }

        m_slots.clear();
        m_slotsCount = 0;
    }
}

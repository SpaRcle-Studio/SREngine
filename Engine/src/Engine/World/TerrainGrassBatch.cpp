//
// Created by Monika on 11.12.2026.
//

#include <Engine/World/TerrainGrassBatch.h>
#include <Engine/World/TerrainGrassRenderer.h>

#include <Utils/ECS/Transform.h>

namespace SR_CORE_NS {
    /// rank инстанса в дробной части: при номере чанка меньше MaxChunks шаг float не больше 2^-13
    static constexpr float_t TerrainGrassMaxPackedRank = 1.f - 1.f / 4096.f;
    static constexpr uint32_t TerrainGrassMinCapacity = 65536;

    TerrainGrassBatch::TerrainGrassBatch() {
        m_commandsVBOs.fill(SR_ID_INVALID);
    }

    int32_t TerrainGrassBatch::AllocateEmptyVBO(SR_GRAPH_NS::Pipeline* pPipeline, uint64_t size) {
        /// AllocateVBO требует начальные данные
        static SR_THREAD_LOCAL SR_UTILS_NS::Vector<uint8_t> zeros;
        if (zeros.size() < size) {
            zeros.resize(size);
        }
        return pPipeline->AllocateVBO(SR_ID_INVALID, size, zeros.data());
    }

    TerrainGrassBatch::~TerrainGrassBatch() {
        if (!m_pPipeline) {
            return;
        }

        if (m_VBO != SR_ID_INVALID) {
            m_pPipeline->FreeVBO(&m_VBO);
        }

        for (auto&& retired : m_retiredVBOs) {
            m_pPipeline->FreeVBO(&retired.VBO);
        }

        for (auto&& VBO : m_commandsVBOs) {
            if (VBO != SR_ID_INVALID) {
                m_pPipeline->FreeVBO(&VBO);
            }
        }
    }

    bool TerrainGrassBatch::Add(TerrainGrassRenderer* pRenderer) {
        std::lock_guard lock(m_mutex);

        for (auto&& member : m_members) {
            if (member.pRenderer == pRenderer) {
                return true;
            }
        }

        uint32_t slot = InvalidSlot;
        if (!m_freeSlots.empty()) {
            slot = m_freeSlots.back();
            m_freeSlots.pop_back();
        }
        else if (m_nextSlot < MaxChunks) {
            slot = m_nextSlot++;
        }
        else {
            SR_WARN("TerrainGrassBatch::Add() : too many chunks with grass, the chunk is not drawn! Max: {}", MaxChunks);
            return false;
        }

        m_members.emplace_back(Member { .pRenderer = pRenderer, .slot = slot });
        MarkCommandsDirty();
        MarkChunksDirty();
        return true;
    }

    void TerrainGrassBatch::Remove(TerrainGrassRenderer* pRenderer) {
        std::lock_guard lock(m_mutex);

        for (SR_UTILS_NS::SizeType i = 0; i < m_members.size(); ++i) {
            if (m_members[i].pRenderer != pRenderer) {
                continue;
            }

            {
                std::lock_guard rendererLock(pRenderer->m_mutex);
                Region region { .start = pRenderer->m_regionStart, .count = pRenderer->m_regionCount };
                ReleaseRegion(region);
                pRenderer->m_regionCount = 0;
                pRenderer->m_uploadedCount = 0;
                pRenderer->m_isDataDirty = !pRenderer->m_pendingInstances.empty();
            }

            m_retiredSlots.emplace_back(RetiredSlot { .slot = m_members[i].slot });
            m_members.erase(m_members.begin() + static_cast<int64_t>(i));
            MarkCommandsDirty();
            MarkChunksDirty();
            break;
        }

        if (m_pLeader == pRenderer) {
            m_pLeader = nullptr;
        }
    }

    void TerrainGrassBatch::SetLeader(TerrainGrassRenderer* pLeader) {
        std::lock_guard lock(m_mutex);
        m_pLeader = pLeader;
    }

    bool TerrainGrassBatch::IsLeader(const TerrainGrassRenderer* pRenderer) const {
        std::lock_guard lock(m_mutex);
        return m_pLeader == pRenderer;
    }

    uint32_t TerrainGrassBatch::GetFrame(SR_GRAPH_NS::Pipeline* pPipeline) const {
        const uint32_t framesCount = SR_MATH_NS::Clamp<uint32_t>(pPipeline->GetSwapchainImagesCount(), 1, SR_MAX_FRAMES_IN_FLIGHT);
        return std::min<uint32_t>(pPipeline->GetCurrentImageIndex(), framesCount - 1);
    }

    void TerrainGrassBatch::ReleaseRegion(Region& region) {
        if (region.count == 0) {
            return;
        }
        m_retiredRegions.emplace_back(RetiredRegion { .region = region });
        region.count = 0;
    }

    bool TerrainGrassBatch::AllocateRegion(uint32_t count, Region& region) {
        for (SR_UTILS_NS::SizeType i = 0; i < m_freeRegions.size(); ++i) {
            auto&& free = m_freeRegions[i];
            if (free.count < count) {
                continue;
            }

            region = Region { .start = free.start, .count = count };
            free.start += count;
            free.count -= count;
            if (free.count == 0) {
                m_freeRegions.erase(m_freeRegions.begin() + static_cast<int64_t>(i));
            }
            return true;
        }
        return false;
    }

    void TerrainGrassBatch::InsertFreeRegion(Region region) {
        SR_UTILS_NS::SizeType index = 0;
        while (index < m_freeRegions.size() && m_freeRegions[index].start < region.start) {
            ++index;
        }

        if (index > 0) {
            auto&& previous = m_freeRegions[index - 1];
            if (previous.start + previous.count == region.start) {
                previous.count += region.count;
                if (index < m_freeRegions.size() && previous.start + previous.count == m_freeRegions[index].start) {
                    previous.count += m_freeRegions[index].count;
                    m_freeRegions.erase(m_freeRegions.begin() + static_cast<int64_t>(index));
                }
                return;
            }
        }

        if (index < m_freeRegions.size() && region.start + region.count == m_freeRegions[index].start) {
            m_freeRegions[index].start = region.start;
            m_freeRegions[index].count += region.count;
            return;
        }

        m_freeRegions.insert(m_freeRegions.begin() + static_cast<int64_t>(index), region);
    }

    void TerrainGrassBatch::UpdateRetired(SR_GRAPH_NS::Pipeline* pPipeline) {
        const uint32_t framesCount = SR_MATH_NS::Clamp<uint32_t>(pPipeline->GetSwapchainImagesCount(), 1, SR_MAX_FRAMES_IN_FLIGHT);
        const uint32_t frame = GetFrame(pPipeline);

        const auto isRebuilt = [frame, framesCount](SR_UTILS_NS::Bitset<SR_MAX_FRAMES_IN_FLIGHT>& rebuiltFrames) {
            rebuiltFrames.Set(frame);
            for (uint32_t i = 0; i < framesCount; ++i) {
                if (!rebuiltFrames.Test(i)) {
                    return false;
                }
            }
            return true;
        };

        for (SR_UTILS_NS::SizeType i = 0; i < m_retiredRegions.size(); ) {
            if (isRebuilt(m_retiredRegions[i].rebuiltFrames)) {
                InsertFreeRegion(m_retiredRegions[i].region);
                m_retiredRegions.erase(m_retiredRegions.begin() + static_cast<int64_t>(i));
            }
            else {
                ++i;
            }
        }

        for (SR_UTILS_NS::SizeType i = 0; i < m_retiredVBOs.size(); ) {
            if (isRebuilt(m_retiredVBOs[i].rebuiltFrames)) {
                pPipeline->FreeVBO(&m_retiredVBOs[i].VBO);
                m_retiredVBOs.erase(m_retiredVBOs.begin() + static_cast<int64_t>(i));
            }
            else {
                ++i;
            }
        }

        for (SR_UTILS_NS::SizeType i = 0; i < m_retiredSlots.size(); ) {
            if (isRebuilt(m_retiredSlots[i].rebuiltFrames)) {
                m_freeSlots.emplace_back(m_retiredSlots[i].slot);
                m_retiredSlots.erase(m_retiredSlots.begin() + static_cast<int64_t>(i));
            }
            else {
                ++i;
            }
        }
    }

    bool TerrainGrassBatch::Grow(SR_GRAPH_NS::Pipeline* pPipeline, uint32_t requiredInstances) {
        SR_TRACY_ZONE;

        const uint32_t capacity = std::max({ requiredInstances + requiredInstances / 2, m_capacity * 2, TerrainGrassMinCapacity });
        const int32_t VBO = AllocateEmptyVBO(pPipeline, static_cast<uint64_t>(capacity) * sizeof(TerrainGrassInstance));
        if (VBO == SR_ID_INVALID) SR_UNLIKELY_ATTRIBUTE {
            SR_ERROR("TerrainGrassBatch::Grow() : failed to allocate grass instance buffer! Instances: {}", capacity);
            return false;
        }

        /// Старый буфер ещё читают закешированные командные буферы других кадров
        if (m_VBO != SR_ID_INVALID) {
            m_retiredVBOs.emplace_back(RetiredVBO { .VBO = m_VBO });
        }

        m_VBO = VBO;
        m_capacity = capacity;
        m_freeRegions.clear();
        m_freeRegions.emplace_back(Region { .start = 0, .count = capacity });
        m_retiredRegions.clear();

        for (auto&& member : m_members) {
            auto&& renderer = *member.pRenderer;
            std::lock_guard rendererLock(renderer.m_mutex);
            renderer.m_regionCount = 0;
            renderer.m_uploadedCount = 0;
            renderer.m_isDataDirty = !renderer.m_pendingInstances.empty();
        }

        return true;
    }

    bool TerrainGrassBatch::Upload(SR_GRAPH_NS::Pipeline* pPipeline, Member& member) {
        auto&& renderer = *member.pRenderer;
        std::lock_guard rendererLock(renderer.m_mutex);

        if (!renderer.m_isDataDirty) {
            return true;
        }

        Region old { .start = renderer.m_regionStart, .count = renderer.m_regionCount };
        ReleaseRegion(old);
        renderer.m_regionCount = 0;
        renderer.m_uploadedCount = 0;

        const uint32_t count = static_cast<uint32_t>(renderer.m_pendingInstances.size());
        if (count == 0 || member.slot == InvalidSlot) {
            renderer.m_isDataDirty = false;
            return true;
        }

        Region region;
        if (!AllocateRegion(count, region)) {
            return false;
        }

        static SR_THREAD_LOCAL SR_UTILS_NS::Vector<TerrainGrassInstance> packed;
        packed.resize(count);
        memcpy(packed.data(), renderer.m_pendingInstances.data(), count * sizeof(TerrainGrassInstance));
        const float_t slot = static_cast<float_t>(member.slot);
        for (auto&& instance : packed) {
            instance.rank = slot + std::min(instance.rank, TerrainGrassMaxPackedRank);
        }

        const uint64_t offset = static_cast<uint64_t>(region.start) * sizeof(TerrainGrassInstance);
        if (!pPipeline->WriteVBO(m_VBO, packed.data(), packed.size() * sizeof(TerrainGrassInstance), offset)) SR_UNLIKELY_ATTRIBUTE {
            SR_ERROR("TerrainGrassBatch::Upload() : failed to write grass instances!");
            InsertFreeRegion(region);
            renderer.m_isDataDirty = false;
            return true;
        }

        renderer.m_regionStart = region.start;
        renderer.m_regionCount = count;
        renderer.m_uploadedCount = count;
        renderer.m_isDataDirty = false;
        return true;
    }

    bool TerrainGrassBatch::UploadMembers(SR_GRAPH_NS::Pipeline* pPipeline) {
        SR_TRACY_ZONE;

        /// Нет места даже после освобождений: буфер растёт, и вся трава заливается в новый заново
        for (uint32_t attempt = 0; attempt < 2; ++attempt) {
            bool isUploaded = true;
            for (auto&& member : m_members) {
                if (!Upload(pPipeline, member)) {
                    isUploaded = false;
                    break;
                }
            }

            if (isUploaded) {
                break;
            }

            uint32_t required = 0;
            for (auto&& member : m_members) {
                std::lock_guard rendererLock(member.pRenderer->m_mutex);
                required += static_cast<uint32_t>(member.pRenderer->m_pendingInstances.size());
            }

            if (!Grow(pPipeline, required)) {
                return false;
            }
        }

        return true;
    }

    void TerrainGrassBatch::RebuildCommands(const std::array<uint32_t, 3>& tierIndexCounts) {
        SR_TRACY_ZONE;

        m_sortedCommands.clear();
        for (auto&& member : m_members) {
            if (!member.isDrawn) {
                continue;
            }

            auto&& renderer = *member.pRenderer;
            std::lock_guard rendererLock(renderer.m_mutex);
            if (renderer.m_isDataDirty || renderer.m_regionCount == 0) {
                continue;
            }

            for (auto&& range : renderer.m_ranges) {
                if (range.start >= renderer.m_uploadedCount || range.tier >= SR_TERRAIN_GRASS_SEGMENT_TIERS) SR_UNLIKELY_ATTRIBUTE {
                    continue;
                }

                SortedCommand sorted;
                sorted.tier = range.tier;
                sorted.distance = range.distance;
                sorted.command.indexCount = tierIndexCounts[range.tier];
                sorted.command.instanceCount = std::min(range.count, renderer.m_uploadedCount - range.start);
                sorted.command.firstInstance = renderer.m_regionStart + range.start;
                m_sortedCommands.emplace_back(sorted);
            }
        }

        /// По ступеням, внутри ступени от ближних к дальним: раньше срабатывает early-Z
        std::sort(m_sortedCommands.begin(), m_sortedCommands.end(), [](const SortedCommand& left, const SortedCommand& right) {
            return left.tier != right.tier ? left.tier < right.tier : left.distance < right.distance;
        });

        m_commands.clear();
        m_tiers = { };
        for (auto&& sorted : m_sortedCommands) {
            auto&& tier = m_tiers[sorted.tier];
            if (tier.count == 0) {
                tier.first = static_cast<uint32_t>(m_commands.size());
            }
            ++tier.count;
            m_commands.emplace_back(sorted.command);
        }

        ++m_commandsVersion;
    }

    bool TerrainGrassBatch::Prepare(SR_GRAPH_NS::Pipeline* pPipeline, const std::array<uint32_t, 3>& tierIndexCounts) {
        SR_TRACY_ZONE;

        if (!pPipeline) SR_UNLIKELY_ATTRIBUTE {
            return false;
        }

        std::lock_guard lock(m_mutex);

        if (!m_pPipeline) {
            m_pPipeline = pPipeline;
        }

        UpdateRetired(pPipeline);

        const uint64_t revision = m_revision;
        bool isChanged = m_commandsRevision != revision || m_commandsIndexCounts != tierIndexCounts;

        if (m_VBO == SR_ID_INVALID) {
            if (!Grow(pPipeline, 0)) {
                return false;
            }
            isChanged = true;
        }

        if (isChanged && !UploadMembers(pPipeline)) {
            return false;
        }

        for (auto&& member : m_members) {
            const bool isDrawn = member.pRenderer->IsActive() && !member.pRenderer->m_isSuppressed;
            if (member.isDrawn != isDrawn) {
                member.isDrawn = isDrawn;
                isChanged = true;
            }
        }

        if (isChanged) {
            RebuildCommands(tierIndexCounts);
            m_commandsRevision = revision;
            m_commandsIndexCounts = tierIndexCounts;
        }

        m_commandsVBO = SR_ID_INVALID;
        if (m_commands.empty()) {
            return false;
        }

        if (!pPipeline->IsIndirectFirstInstanceSupported()) {
            return true;
        }

        const uint32_t frame = GetFrame(pPipeline);
        auto&& commandsVBO = m_commandsVBOs[frame];
        const uint32_t count = static_cast<uint32_t>(m_commands.size());
        if (m_commandsCapacity[frame] < count) {
            /// Буфер кадра читает только его командный буфер, который сейчас перезаписывается
            if (commandsVBO != SR_ID_INVALID) {
                pPipeline->FreeVBO(&commandsVBO);
            }
            const uint32_t capacity = std::max<uint32_t>(count + count / 2, 64);
            commandsVBO = AllocateEmptyVBO(pPipeline, static_cast<uint64_t>(capacity) * sizeof(TerrainGrassDrawCommand));
            m_commandsCapacity[frame] = commandsVBO == SR_ID_INVALID ? 0 : capacity;
            m_uploadedCommandsVersions[frame] = 0;
        }

        if (commandsVBO == SR_ID_INVALID) {
            return true;
        }

        if (m_uploadedCommandsVersions[frame] != m_commandsVersion) {
            if (!pPipeline->WriteVBO(commandsVBO, m_commands.data(), count * sizeof(TerrainGrassDrawCommand))) {
                return true;
            }
            m_uploadedCommandsVersions[frame] = m_commandsVersion;
        }

        m_commandsVBO = commandsVBO;

        return true;
    }

    int32_t TerrainGrassBatch::PrepareChunks(SR_GRAPH_NS::Pipeline* pPipeline) {
        if (!pPipeline) SR_UNLIKELY_ATTRIBUTE {
            return SR_ID_INVALID;
        }

        std::lock_guard lock(m_mutex);

        /// Флаг снимается до чтения матриц: изменение во время сбора попадёт в следующий
        if (m_isChunksDirty.exchange(false)) {
            m_chunksScratch.assign(m_nextSlot, TerrainGrassChunkGPU());
            for (auto&& member : m_members) {
                if (member.slot == InvalidSlot) {
                    continue;
                }

                auto&& renderer = *member.pRenderer;
                auto&& chunk = m_chunksScratch[member.slot];
                if (auto&& pTransform = renderer.GetTransform()) SR_LIKELY_ATTRIBUTE {
                    chunk.origin = pTransform->GetMatrix().GetTranslate();
                }

                std::lock_guard rendererLock(renderer.m_mutex);
                chunk.up = renderer.m_up;
            }

            const bool isChanged = m_chunksScratch.size() != m_chunks.size() ||
                (!m_chunks.empty() && memcmp(m_chunksScratch.data(), m_chunks.data(), m_chunks.size() * sizeof(TerrainGrassChunkGPU)) != 0);
            if (isChanged) {
                m_chunks.swap(m_chunksScratch);
                ++m_chunksVersion;
            }
        }

        const uint32_t frame = GetFrame(pPipeline);
        auto&& pSSBO = m_chunkSSBOs[frame];
        if (!pSSBO) {
            pSSBO = SR_GRAPH_NS::SSBOInstance::Create<TerrainGrassChunkGPU>(MaxChunks, SR_GRAPH_NS::SSBOUsage::CPUToGPU, "grassChunks");
            if (!pSSBO) SR_UNLIKELY_ATTRIBUTE {
                return SR_ID_INVALID;
            }
            m_uploadedChunksVersions[frame] = SR_UINT64_MAX;
        }

        if (m_uploadedChunksVersions[frame] != m_chunksVersion && !m_chunks.empty()) {
            pSSBO->UpdateSSBO(m_chunks.data(), m_chunks.size() * sizeof(TerrainGrassChunkGPU));
            m_uploadedChunksVersions[frame] = m_chunksVersion;
        }

        return pSSBO->GetSSBO();
    }
}

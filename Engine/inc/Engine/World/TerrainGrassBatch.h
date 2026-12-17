//
// Created by Monika on 11.12.2026.
//

#ifndef SR_ENGINE_WORLD_TERRAIN_GRASS_BATCH_H
#define SR_ENGINE_WORLD_TERRAIN_GRASS_BATCH_H

#include <Engine/stdInclude.h>

#include <Graphics/Memory/SSBO.h>
#include <Graphics/Pipeline/Pipeline.h>

#include <Utils/Math/Vector3.h>
#include <Utils/Types/Bitset.h>

namespace SR_CORE_NS {
    class TerrainGrassRenderer;

    /// Положение и "вверх" чанка. Раскладка совпадает с SSBO "grassChunks" в шейдере (std430, 32 байта)
    struct TerrainGrassChunkGPU {
        SR_MATH_NS::FVector3 origin;
        float_t padding0 = 0.f;
        SR_MATH_NS::FVector3 up;
        float_t padding1 = 0.f;

        SR_NODISCARD bool operator==(const TerrainGrassChunkGPU& other) const noexcept = default;
    };

    static_assert(sizeof(TerrainGrassChunkGPU) == 32, "TerrainGrassChunkGPU must be 32 bytes!");

    /// Раскладка VkDrawIndexedIndirectCommand
    struct TerrainGrassDrawCommand {
        uint32_t indexCount = 0;
        uint32_t instanceCount = 0;
        uint32_t firstIndex = 0;
        int32_t vertexOffset = 0;
        uint32_t firstInstance = 0;
    };

    static_assert(sizeof(TerrainGrassDrawCommand) == 20, "TerrainGrassDrawCommand must match VkDrawIndexedIndirectCommand!");

    /// Трава всех чанков в одном буфере инстансов: каждый рендерер чанка занимает в нём участок, а рисует всю траву
    /// один из них (ведущий) - по вызову на ступень детализации. Номер чанка лежит в целой части rank инстанса,
    /// по нему шейдер берёт положение и "вверх" чанка из SSBO "grassChunks".
    /// Состав и участки меняются под мьютексом в потоке сцены, заливка и отрисовка - в потоке рендера.
    /// @noCopyable
    class TerrainGrassBatch final : public SR_HTYPES_NS::RefObject<TerrainGrassBatch> {
        using Super = SR_HTYPES_NS::RefObject<TerrainGrassBatch>;
    public:
        using Ptr = SR_HTYPES_NS::Ref<TerrainGrassBatch>;

        /// Номер чанка в целой части rank: при большем числе rank теряет точность
        static constexpr uint32_t MaxChunks = 2048;
        static constexpr uint32_t InvalidSlot = SR_UINT32_MAX;

        struct TierDraws {
            uint32_t first = 0;
            uint32_t count = 0;
        };

    public:
        TerrainGrassBatch();
        ~TerrainGrassBatch();

    public:
        /// Поток сцены. false - нет свободного номера чанка, рендерер не рисуется
        bool Add(TerrainGrassRenderer* pRenderer);
        /// Поток сцены. Участок рендерера освобождается, когда его перестанут читать закешированные командные буферы
        void Remove(TerrainGrassRenderer* pRenderer);

        /// Поток сцены. Рисует только ведущий: он должен быть в очереди рендера (активен и зарегистрирован)
        void SetLeader(TerrainGrassRenderer* pLeader);
        SR_NODISCARD bool IsLeader(const TerrainGrassRenderer* pRenderer) const;

        /// Изменились инстансы или диапазоны отрисовки рендерера: без этого Prepare повторяет прежние вызовы
        void MarkCommandsDirty() noexcept { ++m_revision; }
        /// Изменилось положение или "вверх" чанка: без этого PrepareChunks оставляет прежние значения
        void MarkChunksDirty() noexcept { m_isChunksDirty = true; }

        /// Поток рендера, во время записи командного буфера. Заливает изменённую траву чанков и собирает вызовы
        /// по ступеням (tierIndexCounts - индексов на инстанс). false - рисовать нечего
        bool Prepare(SR_GRAPH_NS::Pipeline* pPipeline, const std::array<uint32_t, 3>& tierIndexCounts);

        /// Результат Prepare
        SR_NODISCARD int32_t GetInstancesVBO() const noexcept { return m_VBO; }
        /// SR_ID_INVALID - indirect с firstInstance не поддерживается, вызовы рисуются по одному из GetCommands
        SR_NODISCARD int32_t GetCommandsVBO() const noexcept { return m_commandsVBO; }
        SR_NODISCARD const SR_UTILS_NS::Vector<TerrainGrassDrawCommand>& GetCommands() const noexcept { return m_commands; }
        SR_NODISCARD const TierDraws& GetTier(uint32_t tier) const noexcept { return m_tiers[tier]; }

        /// Поток рендера. Заливает положения чанков в SSBO текущего кадра и возвращает его
        SR_NODISCARD int32_t PrepareChunks(SR_GRAPH_NS::Pipeline* pPipeline);

    private:
        struct Region {
            uint32_t start = 0;
            uint32_t count = 0;
        };

        struct RetiredRegion {
            Region region;
            SR_UTILS_NS::Bitset<SR_MAX_FRAMES_IN_FLIGHT> rebuiltFrames;
        };

        struct RetiredVBO {
            int32_t VBO = SR_ID_INVALID;
            SR_UTILS_NS::Bitset<SR_MAX_FRAMES_IN_FLIGHT> rebuiltFrames;
        };

        struct RetiredSlot {
            uint32_t slot = InvalidSlot;
            SR_UTILS_NS::Bitset<SR_MAX_FRAMES_IN_FLIGHT> rebuiltFrames;
        };

        struct Member {
            TerrainGrassRenderer* pRenderer = nullptr;
            uint32_t slot = InvalidSlot;
            bool isDrawn = false;
        };

        struct SortedCommand {
            TerrainGrassDrawCommand command;
            uint32_t tier = 0;
            float_t distance = 0.f;
        };

    private:
        /// Под m_mutex
        void ReleaseRegion(Region& region);
        SR_NODISCARD bool AllocateRegion(uint32_t count, Region& region);
        void InsertFreeRegion(Region region);
        bool Grow(SR_GRAPH_NS::Pipeline* pPipeline, uint32_t requiredInstances);
        bool Upload(SR_GRAPH_NS::Pipeline* pPipeline, Member& member);
        bool UploadMembers(SR_GRAPH_NS::Pipeline* pPipeline);
        void RebuildCommands(const std::array<uint32_t, 3>& tierIndexCounts);
        void UpdateRetired(SR_GRAPH_NS::Pipeline* pPipeline);
        SR_NODISCARD uint32_t GetFrame(SR_GRAPH_NS::Pipeline* pPipeline) const;
        SR_NODISCARD static int32_t AllocateEmptyVBO(SR_GRAPH_NS::Pipeline* pPipeline, uint64_t size);

    private:
        mutable std::mutex m_mutex;

        SR_UTILS_NS::Vector<Member> m_members;
        SR_UTILS_NS::Vector<uint32_t> m_freeSlots;
        /// Инстансы с этим номером ещё могут рисовать закешированные командные буферы: номер нельзя отдать другому чанку
        SR_UTILS_NS::Vector<RetiredSlot> m_retiredSlots;
        uint32_t m_nextSlot = 0;
        TerrainGrassRenderer* m_pLeader = nullptr;

        SR_GRAPH_NS::Pipeline::Ptr m_pPipeline;
        int32_t m_VBO = SR_ID_INVALID;
        uint32_t m_capacity = 0;
        /// Свободные участки по возрастанию начала, соседние слиты
        SR_UTILS_NS::Vector<Region> m_freeRegions;
        SR_UTILS_NS::Vector<RetiredRegion> m_retiredRegions;
        SR_UTILS_NS::Vector<RetiredVBO> m_retiredVBOs;

        SR_UTILS_NS::Vector<SortedCommand> m_sortedCommands;
        SR_UTILS_NS::Vector<TerrainGrassDrawCommand> m_commands;
        std::array<TierDraws, 3> m_tiers = { };
        /// Буфер команд на кадр: его читает только командный буфер этого кадра
        std::array<int32_t, SR_MAX_FRAMES_IN_FLIGHT> m_commandsVBOs = { };
        std::array<uint32_t, SR_MAX_FRAMES_IN_FLIGHT> m_commandsCapacity = { };
        int32_t m_commandsVBO = SR_ID_INVALID;

        std::atomic<uint64_t> m_revision = 1;
        /// Значения, по которым собраны m_commands
        uint64_t m_commandsRevision = 0;
        std::array<uint32_t, 3> m_commandsIndexCounts = { };
        uint64_t m_commandsVersion = 0;
        std::array<uint64_t, SR_MAX_FRAMES_IN_FLIGHT> m_uploadedCommandsVersions = { };

        std::atomic<bool> m_isChunksDirty = true;
        SR_UTILS_NS::Vector<TerrainGrassChunkGPU> m_chunks;
        SR_UTILS_NS::Vector<TerrainGrassChunkGPU> m_chunksScratch;
        uint64_t m_chunksVersion = 0;
        std::array<SR_GRAPH_NS::SSBOInstance::Ptr, SR_MAX_FRAMES_IN_FLIGHT> m_chunkSSBOs;
        std::array<uint64_t, SR_MAX_FRAMES_IN_FLIGHT> m_uploadedChunksVersions = { };

    };
}

#endif //SR_ENGINE_WORLD_TERRAIN_GRASS_BATCH_H

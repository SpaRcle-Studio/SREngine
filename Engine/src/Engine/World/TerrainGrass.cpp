//
// Created by Monika on 27.09.2026.
//

#include <Engine/World/TerrainGrass.h>
#include <Engine/World/Terrain.h>
#include <Engine/World/TerrainGrassBender.h>

#include <Graphics/Material/BaseMaterial.h>
#include <Graphics/Render/RenderScene.h>

#include <Utils/ECS/GameObject.h>
#include <Utils/FileSystem/PathDataAccessor.h>
#include <Utils/Platform/Platform.h>

#include <Codegen/TerrainGrass.generated.hpp>

namespace SR_CORE_NS {
    struct TerrainGrassThreadLocal {
        struct RawInstance {
            TerrainGrassInstance instance;
            uint32_t cell = 0;
        };
        struct Candidate {
            TerrainGrassBenderGPU data;
            float_t priority = 0.f;
        };
        SR_UTILS_NS::Vector<TerrainGrass::Result> results;
        SR_UTILS_NS::Vector<Candidate> candidates;
        SR_UTILS_NS::Vector<RawInstance> raw;
        SR_UTILS_NS::Vector<float_t> materialWeights;
        SR_UTILS_NS::Vector<uint32_t> offsets;
        SR_UTILS_NS::Vector<uint32_t> cursors;
        SR_UTILS_NS::Vector<float_t> vertexNoise;
    };
    static SR_THREAD_LOCAL TerrainGrassThreadLocal gTerrainGrass;

    namespace {
        SR_NODISCARD SR_FORCE_INLINE uint32_t GrassHash(uint32_t x) noexcept {
            /// lowbias32
            x ^= x >> 16;
            x *= 0x7feb352dU;
            x ^= x >> 15;
            x *= 0x846ca68bU;
            x ^= x >> 16;
            return x;
        }

        SR_NODISCARD SR_FORCE_INLINE uint32_t GrassHash(int32_t x, int32_t y, int32_t z, uint32_t seed) noexcept {
            uint32_t h = GrassHash(static_cast<uint32_t>(x) + seed * 0x9E3779B9U);
            h = GrassHash(h ^ static_cast<uint32_t>(y) * 0x85EBCA6BU);
            h = GrassHash(h ^ static_cast<uint32_t>(z) * 0xC2B2AE35U);
            return h;
        }

        SR_NODISCARD SR_FORCE_INLINE float_t GrassToFloat(uint32_t h) noexcept {
            return static_cast<float_t>(h >> 8) * (1.f / 16777216.f);
        }

        /// Значения шума в углах последней ячейки решётки. Соседние травинки почти всегда попадают в ту же ячейку.
        struct GrassNoiseCell {
            int32_t ix = INT32_MIN;
            int32_t iz = INT32_MIN;
            float_t a = 0.f;
            float_t b = 0.f;
            float_t c = 0.f;
            float_t d = 0.f;
        };

        static constexpr uint32_t SR_GRASS_FBM_OCTAVES = 3;

        /// Value noise [0, 1] по мировым XZ
        SR_NODISCARD float_t GrassValueNoise(float_t x, float_t z, uint32_t seed, GrassNoiseCell& cell) noexcept {
            const float_t fx = std::floor(x);
            const float_t fz = std::floor(z);
            const auto ix = static_cast<int32_t>(fx);
            const auto iz = static_cast<int32_t>(fz);
            float_t tx = x - fx;
            float_t tz = z - fz;
            tx = tx * tx * (3.f - 2.f * tx);
            tz = tz * tz * (3.f - 2.f * tz);

            if (cell.ix != ix || cell.iz != iz) {
                cell.ix = ix;
                cell.iz = iz;
                cell.a = GrassToFloat(GrassHash(ix, 0, iz, seed));
                cell.b = GrassToFloat(GrassHash(ix + 1, 0, iz, seed));
                cell.c = GrassToFloat(GrassHash(ix, 0, iz + 1, seed));
                cell.d = GrassToFloat(GrassHash(ix + 1, 0, iz + 1, seed));
            }

            const float_t ab = cell.a + (cell.b - cell.a) * tx;
            const float_t cd = cell.c + (cell.d - cell.c) * tx;
            return ab + (cd - ab) * tz;
        }

        SR_NODISCARD float_t GrassFbm(float_t x, float_t z, uint32_t seed, std::array<GrassNoiseCell, SR_GRASS_FBM_OCTAVES>& cells) noexcept {
            float_t sum = 0.f;
            float_t amplitude = 0.5f;
            float_t norm = 0.f;
            for (uint32_t octave = 0; octave < SR_GRASS_FBM_OCTAVES; ++octave) {
                sum += GrassValueNoise(x, z, seed + octave * 7919U, cells[octave]) * amplitude;
                norm += amplitude;
                x *= 2.03f;
                z *= 2.03f;
                amplitude *= 0.5f;
            }
            return sum / norm;
        }

        SR_NODISCARD SR_FORCE_INLINE float_t GrassSmoothStep(float_t edge0, float_t edge1, float_t x) noexcept {
            if (edge1 <= edge0) {
                return x >= edge1 ? 1.f : 0.f;
            }
            const float_t t = std::clamp((x - edge0) / (edge1 - edge0), 0.f, 1.f);
            return t * t * (3.f - 2.f * t);
        }
    }

    TerrainGrass::TerrainGrass() { }

    TerrainGrass::~TerrainGrass() {
        StopWorker();
    }

    TerrainGrassLodParams TerrainGrass::GetLodParams() const {
        TerrainGrassLodParams params;
        params.fullDensityDistance = std::max(0.f, m_fullDensityDistance);
        params.maxDistance = std::max(params.fullDensityDistance + 0.01f, m_maxDistance);
        params.falloff = std::max(0.01f, m_falloff);
        params.minKeep = std::clamp(m_minKeep, 0.f, 1.f);
        params.segmentsLodDistance = m_segmentsLodDistance;
        params.farSegmentsLodDistance = m_farSegmentsLodDistance;
        params.segments = std::clamp<uint32_t>(m_segments, 1, SR_TERRAIN_GRASS_MAX_SEGMENTS);
        params.lowSegments = std::clamp<uint32_t>(m_lowSegments, 1, params.segments);
        params.farSegments = std::clamp<uint32_t>(m_farSegments, 1, params.lowSegments);
        params.cardQuads = std::clamp<uint32_t>(m_cardQuads, 1, SR_TERRAIN_GRASS_MAX_CARD_QUADS);
        params.lowCardQuads = std::clamp<uint32_t>(m_lowCardQuads, 1, params.cardQuads);
        params.farCardQuads = std::clamp<uint32_t>(m_farCardQuads, 1, params.lowCardQuads);
        params.curvedCards = m_curvedCards;
        params.densityScale = std::clamp(m_densityScale, 0.f, 1.f);
        return params;
    }

    TerrainGrass::Settings TerrainGrass::MakeSettings() const {
        Settings settings;
        settings.density = std::max(0.f, m_renderMode == TerrainGrassRenderMode::Cards ? m_cardsDensity : m_density);
        settings.cellSize = std::max(1.f, m_cellSize);
        settings.slopeMin = m_slopeMin;
        settings.slopeMax = m_slopeMax;
        settings.noiseScale = m_noiseScale;
        settings.noiseThreshold = m_noiseThreshold;
        settings.noiseContrast = m_noiseContrast;
        settings.detailNoiseScale = m_detailNoiseScale;
        settings.maxInstancesPerChunk = m_maxInstancesPerChunk;
        settings.seed = m_seed;
        settings.allowedMaterials.assign(m_allowedMaterials.begin(), m_allowedMaterials.end());
        settings.materialWeightDensity = m_materialWeightDensity;
        settings.materialWeightThreshold = std::clamp(m_materialWeightThreshold, 0.f, 1.f);
        settings.lod = GetLodParams();
        settings.generationMargin = std::max(0.f, m_generationMargin);
        settings.clumpSize = std::max(0.01f, m_clumpSize);
        settings.dryNoiseScale = std::max(0.f, m_dryNoiseScale);
        settings.colorNoiseScale = std::max(0.f, m_colorNoiseScale);
        return settings;
    }

    void TerrainGrass::StartWorker() {
        SR_TRACY_ZONE;
        if (m_worker) {
            return;
        }

        m_stopWorker = false;

        if (!SR_HTYPES_NS::Thread::Factory::Instance().Create(m_worker, "Terrain grass", &TerrainGrass::WorkerStep, this)) {
            SR_ERROR("TerrainGrass::StartWorker() : failed to create thread!");
            m_worker = nullptr;
            return;
        }
    }

    void TerrainGrass::StopWorker() {
        {
            std::lock_guard lock(m_queueMutex);
            m_stopWorker = true;
            m_tasks.clear();
        }

        if (m_worker) {
            m_worker->TryJoin();
            m_worker->Free();
            m_worker = nullptr;
        }

        std::lock_guard lock(m_queueMutex);
        m_results.clear();
    }

    void TerrainGrass::Shutdown() {
        SR_TRACY_ZONE;

        StopWorker();

        for (auto&& pRenderer : m_renderers) {
            if (pRenderer) {
                pRenderer->ClearInstances();
                pRenderer->SetBatch(TerrainGrassBatch::Ptr());
            }
        }

        m_renderers.clear();
        m_generations.clear();
        m_sources.clear();
        if (m_pLeader) {
            m_pLeader->SetLeader(false);
            m_pLeader = nullptr;
        }
        m_trails.clear();
        m_benderData.clear();
        if (m_pBenders) {
            m_pBenders->SetBenders(m_benderData);
        }
    }

    bool TerrainGrass::WorkerStep() {
        if (m_stopWorker) {
            return false;
        }

        Task task;
        Settings settings;
        bool hasTask = false;
        {
            std::lock_guard lock(m_queueMutex);
            if (!m_tasks.empty()) {
                /// Не FIFO: при движении наблюдателя в очередь встают перегенерации всех чанков, и первая генерация
                /// нового чанка ждала бы их все (а с ней - и смена LOD). Сначала срочные, затем ближние.
                /// Перегенерация срочная, если наблюдатель подошёл ближе запаса прошлой генерации: LOD-кривая уже проредила
                /// траву вблизи (у LOD0 кривая при генерации не применяется). Иначе при полёте ближний чанк стоял без травы,
                /// пока шли первые генерации дальних
                const float_t urgentDeficit = std::max(1.f, m_generationMargin);
                const auto isUrgent = [urgentDeficit](const Task& item, float_t distance) {
                    if (item.isInitial) {
                        return true;
                    }
                    const bool isThinnedByLod = item.pMesh && item.pMesh->data.terrainLod > 0;
                    return isThinnedByLod && item.appliedDistance - distance > urgentDeficit;
                };

                uint64_t best = 0;
                float_t bestDistance = DistanceToBounds(m_queueObserver, m_tasks[0].boundsMin, m_tasks[0].boundsMax);
                bool isBestUrgent = isUrgent(m_tasks[0], bestDistance);
                for (uint64_t i = 1; i < m_tasks.size(); ++i) {
                    const Task& candidate = m_tasks[i];
                    const float_t distance = DistanceToBounds(m_queueObserver, candidate.boundsMin, candidate.boundsMax);
                    const bool isCandidateUrgent = isUrgent(candidate, distance);
                    if (isCandidateUrgent != isBestUrgent) {
                        if (isCandidateUrgent) {
                            best = i;
                            bestDistance = distance;
                            isBestUrgent = true;
                        }
                        continue;
                    }
                    if (distance < bestDistance) {
                        best = i;
                        bestDistance = distance;
                    }
                }

                task = std::move(m_tasks[best]);
                m_tasks.erase(m_tasks.begin() + static_cast<int64_t>(best));
                settings = MakeSettings();
                hasTask = true;
            }
        }

        if (!hasTask) {
        #ifdef SR_THREADS_ALLOWED
            SR_PLATFORM_NS::Sleep(5);
        #endif
            return true;
        }

        SR_TRACY_ZONE;

        Result result = Generate(settings, std::move(task));

        std::lock_guard lock(m_queueMutex);
        if (m_stopWorker) {
            return false;
        }
        m_results.emplace_back(std::move(result));

        return true;
    }

    uint64_t TerrainGrass::NextGeneration(TerrainGrassRenderer* pRenderer) {
        const uint64_t generation = ++m_generationCounter;
        m_generations[pRenderer] = generation;
        return generation;
    }

    SR_HTYPES_NS::Ref<TerrainGrassRenderer> TerrainGrass::GetOrCreateRenderer(ITerrainChunk& chunk) {
        auto&& pObject = chunk.GetObject();
        if (!pObject) {
            return nullptr;
        }

        if (auto&& pRenderer = pObject->GetComponent<TerrainGrassRenderer>()) {
            return pRenderer;
        }

        auto&& pRenderer = pObject->AddComponent<TerrainGrassRenderer>();
        if (!pRenderer) {
            SR_ERROR("TerrainGrass::GetOrCreateRenderer() : failed to add grass renderer to chunk object!");
            return nullptr;
        }

        ApplyRenderMode(*pRenderer, true);

        return pRenderer;
    }

    void TerrainGrass::ApplyRenderMode(TerrainGrassRenderer& renderer, bool force) const {
        if (!force && renderer.GetRenderMode() == m_renderMode) {
            return;
        }

        renderer.SetRenderMode(m_renderMode);

        const SR_UTILS_NS::Path& material = m_renderMode == TerrainGrassRenderMode::Cards ? m_cardsMaterial : m_material;
        if (!material.empty()) {
            renderer.SetMaterial(material);
        }
    }

    void TerrainGrass::UpdateRenderMode() {
        if (m_appliedRenderMode == m_renderMode) {
            return;
        }

        SR_TRACY_ZONE;

        m_appliedRenderMode = m_renderMode;

        for (auto&& pRenderer : m_renderers) {
            if (pRenderer->GetRenderMode() == m_renderMode) {
                continue;
            }

            ApplyRenderMode(*pRenderer, false);

            auto&& pIt = m_sources.find(pRenderer.Get());
            if (pIt == m_sources.end()) {
                continue;
            }

            /// Плотность режимов различается на порядок: старые инстансы новым материалом не рисуем
            pRenderer->ClearInstances();
            QueueGeneration(pRenderer, pIt->second, pIt->second.observer);
        }

        m_forceLodUpdate = true;
    }

    void TerrainGrass::OnChunkGenerated(Terrain& terrain, ITerrainChunk& chunk, const SourceMeshPtr& pMesh) {
        SR_TRACY_ZONE;

        if (!m_enabled) {
            return;
        }

        chunk.SetGrass(this);

        if (!pMesh || pMesh->data.indices.empty()) {
            /// Травы у чанка нет. Рендерер не создаём, а оставшийся от прошлого владельца объекта - сбрасываем
            OnChunkDeactivated(chunk);
            return;
        }

        auto&& pRenderer = GetOrCreateRenderer(chunk);
        if (!pRenderer) {
            return;
        }

        ApplyRenderMode(*pRenderer, false);

        if (m_renderers.find(pRenderer) == m_renderers.end()) {
            m_renderers.emplace_back(pRenderer);
        }

        pRenderer->SetCastShadows(m_castShadows);
        pRenderer->SetUseColorBuffer(false);

        if (!m_pBenders) {
            m_pBenders = new TerrainGrassBenders();
        }
        pRenderer->SetBenders(m_pBenders);
        pRenderer->SetUpDirection(pMesh->data.up);

        if (!m_pBatch) {
            m_pBatch = new TerrainGrassBatch();
        }
        pRenderer->SetBatch(m_pBatch);

        Source& source = m_sources[pRenderer.Get()];
        source.isApplied = false;
        source.pMesh = pMesh;
        source.observer = terrain.GetObserver().position;

        QueueGeneration(pRenderer, source, source.observer);
    }

    float_t TerrainGrass::DistanceToBounds(const SR_MATH_NS::FVector3& point, const SR_MATH_NS::FVector3& boundsMin, const SR_MATH_NS::FVector3& boundsMax) {
        const SR_MATH_NS::FVector3 closest(
            std::clamp(point.x, boundsMin.x, boundsMax.x),
            std::clamp(point.y, boundsMin.y, boundsMax.y),
            std::clamp(point.z, boundsMin.z, boundsMax.z)
        );
        return (point - closest).Length();
    }

    float_t TerrainGrass::FarthestDistanceToBounds(const SR_MATH_NS::FVector3& point, const SR_MATH_NS::FVector3& boundsMin, const SR_MATH_NS::FVector3& boundsMax) {
        const SR_MATH_NS::FVector3 farthest(
            std::max(std::abs(point.x - boundsMin.x), std::abs(point.x - boundsMax.x)),
            std::max(std::abs(point.y - boundsMin.y), std::abs(point.y - boundsMax.y)),
            std::max(std::abs(point.z - boundsMin.z), std::abs(point.z - boundsMax.z))
        );
        return farthest.Length();
    }

    float_t TerrainGrass::MaxApproachToBounds(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const SR_MATH_NS::FVector3& boundsMin, const SR_MATH_NS::FVector3& boundsMax) {
        /// |p - from|^2 - |p - to|^2 = 2 (p - from)·delta - |delta|^2 линейна по p, максимум - в углу области.
        /// Делится на нижнюю оценку |p - from| + |p - to|. Сама разность не больше |delta|
        const SR_MATH_NS::FVector3 delta = to - from;
        const float_t moved = delta.Length();

        float_t projection = 0.f;
        for (uint32_t axis = 0; axis < 3; ++axis) {
            const float_t corner = delta[axis] > 0.f ? boundsMax[axis] : boundsMin[axis];
            projection += (corner - from[axis]) * delta[axis];
        }

        const float_t numerator = 2.f * projection - moved * moved;
        if (numerator <= 0.f) {
            return 0.f;
        }

        const float_t denominator = DistanceToBounds(from, boundsMin, boundsMax) + DistanceToBounds(to, boundsMin, boundsMax);
        if (denominator <= 1e-3f) {
            return moved;
        }

        return std::min(moved, numerator / denominator);
    }

    bool TerrainGrass::IsRegenerationNeeded(Source& source, const SR_MATH_NS::FVector3& observer, float_t threshold, float_t instanceMaxDistance) {
        if (source.observer.Distance(observer) < threshold) {
            return false;
        }

        /// Обрезанный лимитом результат зависит от точки генерации целиком
        if (source.isTruncated || !source.pMesh) {
            return true;
        }

        auto&& mesh = source.pMesh->data;
        const SR_MATH_NS::FVector3 boundsSize = mesh.bounds.max - mesh.bounds.min;
        if (boundsSize.x <= 0.f || boundsSize.y <= 0.f || boundsSize.z <= 0.f) {
            return true;
        }

        const SR_MATH_NS::FVector3 boundsMin = mesh.origin + mesh.bounds.min;
        const SR_MATH_NS::FVector3 boundsMax = mesh.origin + mesh.bounds.max;

        if (mesh.terrainLod == 0) {
            /// LOD-кривая к LOD0 при генерации не применяется, от наблюдателя зависит только отсечение дальше instanceMaxDistance.
            /// Чанк целиком ближе отсечки от обеих точек - результат был бы тем же, переносится только точка генерации
            const float_t cutoff = instanceMaxDistance - 1.f;
            if (FarthestDistanceToBounds(source.observer, boundsMin, boundsMax) < cutoff && FarthestDistanceToBounds(observer, boundsMin, boundsMax) < cutoff) {
                source.observer = observer;
                return false;
            }
            return true;
        }

        /// Плотность сгенерирована на (дистанция от точки генерации - generationMargin). Рендерер рисует префикс по rank,
        /// поэтому лишняя плотность у отдалившихся частей чанка не видна - не хватить её может только там, куда наблюдатель приблизился.
        /// Точка генерации не переносится: запас отсчитывается от неё
        return MaxApproachToBounds(source.observer, observer, boundsMin, boundsMax) >= threshold;
    }

    void TerrainGrass::QueueGeneration(const SR_HTYPES_NS::Ref<TerrainGrassRenderer>& pRenderer, Source& source, const SR_MATH_NS::FVector3& appliedObserver) {
        source.isPending = true;
        const uint64_t generation = NextGeneration(const_cast<TerrainGrassRenderer*>(pRenderer.Get()));

        StartWorker();

        /// Границы чанка в координатах террейна, без границ - его начало
        SR_MATH_NS::FVector3 boundsMin = source.observer;
        SR_MATH_NS::FVector3 boundsMax = source.observer;
        if (source.pMesh) {
            auto&& mesh = source.pMesh->data;
            const SR_MATH_NS::FVector3 boundsSize = mesh.bounds.max - mesh.bounds.min;
            boundsMin = mesh.origin;
            boundsMax = mesh.origin;
            if (boundsSize.x > 0.f && boundsSize.y > 0.f && boundsSize.z > 0.f) {
                boundsMin = mesh.origin + mesh.bounds.min;
                boundsMax = mesh.origin + mesh.bounds.max;
            }
        }

        std::lock_guard lock(m_queueMutex);
        /// Если по этому чанку уже стоит задача - она устарела
        m_tasks.erase_if([&](const Task& task) { return task.pRenderer == pRenderer; });
        m_tasks.emplace_back(Task {
            .generation = generation,
            .pRenderer = pRenderer,
            .pMesh = source.pMesh,
            .observer = source.observer,
            .isInitial = !source.isApplied,
            .boundsMin = boundsMin,
            .boundsMax = boundsMax,
            .appliedDistance = DistanceToBounds(appliedObserver, boundsMin, boundsMax)
        });
    }

    void TerrainGrass::UpdateRegeneration(const SR_MATH_NS::FVector3& observer) {
        SR_TRACY_ZONE;

        /// Травинки сгенерированы с плотностью LOD относительно точки генерации с запасом generationMargin.
        /// Пока наблюдатель в пределах regenerateDistance от неё - запаса хватает, иначе вблизи станет редко.
        const float_t threshold = std::max(1.f, std::min(m_regenerateDistance, m_generationMargin));
        const float_t instanceMaxDistance = GetLodParams().maxDistance + std::max(0.f, m_generationMargin);
        for (auto&& pRenderer : m_renderers) {
            auto&& pIt = m_sources.find(pRenderer.Get());
            if (pIt == m_sources.end() || pIt->second.isPending) {
                continue;
            }
            if (!IsRegenerationNeeded(pIt->second, observer, threshold, instanceMaxDistance)) {
                continue;
            }
            const SR_MATH_NS::FVector3 appliedObserver = pIt->second.observer;
            pIt->second.observer = observer;
            QueueGeneration(pRenderer, pIt->second, appliedObserver);
        }
    }

    bool TerrainGrass::IsChunkReady(const ITerrainChunk& chunk) const {
        auto&& pObject = chunk.GetObject();
        if (!pObject || !m_enabled) {
            return true;
        }

        auto&& pRenderer = pObject->GetComponent<TerrainGrassRenderer>();
        if (!pRenderer) {
            return true;
        }

        auto&& pIt = m_sources.find(pRenderer.Get());
        /// Нет источника - травы у чанка нет (пустой меш или LOD без травы)
        return pIt == m_sources.end() || pIt->second.isApplied;
    }

    void TerrainGrass::OnChunkDeactivated(ITerrainChunk& chunk) {
        SR_TRACY_ZONE;

        auto&& pObject = chunk.GetObject();
        if (!pObject) {
            return;
        }

        auto&& pRenderer = pObject->GetComponent<TerrainGrassRenderer>();
        if (!pRenderer) {
            return;
        }

        {
            std::lock_guard lock(m_queueMutex);
            m_tasks.erase_if([&](const Task& task) { return task.pRenderer == pRenderer; });
        }

        pRenderer->ClearInstances();

        /// Объект чанка может быть уничтожен пулом, поэтому рендерер больше не отслеживается.
        /// Результаты генерации, которые ещё в полёте, отбросятся: поколения для рендерера больше нет.
        m_generations.erase(pRenderer.Get());
        m_sources.erase(pRenderer.Get());
        m_renderers.erase_if([&](const SR_HTYPES_NS::Ref<TerrainGrassRenderer>& pItem) { return pItem == pRenderer; });

        /// Участок общего буфера освобождается, когда его перестанут читать закешированные командные буферы
        pRenderer->SetBatch(TerrainGrassBatch::Ptr());
        if (m_pLeader == pRenderer) {
            m_pLeader->SetLeader(false);
            m_pLeader = nullptr;
        }
    }

    void TerrainGrass::Update(Terrain& terrain, float_t dt) {
        SR_TRACY_ZONE;

        if (!m_enabled) {
            if (!m_renderers.empty()) {
                Shutdown();
            }
            return;
        }

        /// До применения результатов: перегенерация сменит поколение, и результаты со старой плотностью отбросятся
        UpdateRenderMode();

        /// ---- применяем готовые результаты генерации
        {
            {
                std::lock_guard lock(m_queueMutex);
                gTerrainGrass.results.swap(m_results);
            }

            for (auto&& result : gTerrainGrass.results) {
                auto&& pIt = m_generations.find(result.pRenderer.Get());
                if (pIt == m_generations.end() || pIt->second != result.generation) {
                    continue; /// чанк успели перегенерировать или выгрузить
                }
                if (auto&& pSource = m_sources.find(result.pRenderer.Get()); pSource != m_sources.end()) {
                    pSource->second.isPending = false;
                    pSource->second.isApplied = true;
                    pSource->second.isTruncated = result.isTruncated;
                }
                result.pRenderer->SetInstances(std::move(result.instances), std::move(result.cells));
                m_forceLodUpdate = true;
            }

            gTerrainGrass.results.clear();
        }

        UpdateBenders(dt, terrain.GetTerrainOrigin());
        UpdateLeader();

        /// ---- LOD / отсечение по ячейкам
        const auto observer = terrain.GetObserver();

        {
            std::lock_guard lock(m_queueMutex);
            m_queueObserver = observer.position;
        }

        UpdateRegeneration(observer.position);

        const auto lodParams = GetLodParams();

        /// Конус видимости с запасом m_cullMarginDegrees: пока камера поворачивается в его пределах,
        /// отсечение не пересчитывается (и командные буферы не пересобираются).
        TerrainGrassCullCone cone;
        const bool canCull = m_frustumCulling && observer.fovY > 0.f && observer.aspect > 0.f && observer.direction.Length() > 0.5f;
        if (canCull) {
            const float_t tanHalfY = std::tan(observer.fovY * 0.5f);
            const float_t tanHalfX = tanHalfY * observer.aspect;
            const float_t diagonalHalfAngle = std::atan(std::sqrt(tanHalfX * tanHalfX + tanHalfY * tanHalfY));
            cone.position = observer.position;
            cone.direction = observer.direction.Normalized();
            cone.halfAngle = std::min(diagonalHalfAngle + SR_RAD(std::max(0.f, m_cullMarginDegrees)), SR_RAD(179.f));
        }

        const float_t margin = SR_RAD(std::max(0.f, m_cullMarginDegrees));
        const bool moved = (observer.position - m_lastObserverPosition).Length() > 0.5f;
        const bool rotated = canCull && std::acos(std::clamp(cone.direction.Dot(m_lastObserverDirection), -1.f, 1.f)) > margin * 0.5f;
        const bool paramsChanged = !(lodParams == m_lastLodParams) || canCull != m_lastCanCull;

        if (!moved && !rotated && !paramsChanged && !m_forceLodUpdate) {
            return;
        }

        m_lastObserverPosition = observer.position;
        m_lastObserverDirection = cone.direction;
        m_lastLodParams = lodParams;
        m_lastCanCull = canCull;
        m_forceLodUpdate = false;

        const TerrainGrassCullCone* pCone = canCull ? &cone : nullptr;

        uint32_t total = 0;
        uint32_t drawn = 0;

        for (auto&& pRenderer : m_renderers) {
            pRenderer->SetCastShadows(m_castShadows);
            pRenderer->SetUseColorBuffer(false);
            pRenderer->UpdateLod(observer.position, lodParams, pCone);
            total += pRenderer->GetInstancesCount();
            drawn += pRenderer->GetDrawnInstancesCount();
        }

        m_totalInstances = total;
        m_drawnInstances = drawn;
    }

    void TerrainGrass::OnOriginShifted(const SR_MATH_NS::FVector3& delta) {
        for (auto&& [pOwner, trail] : m_trails) {
            for (auto&& point : trail.points) {
                point.position -= delta;
            }
        }
    }

    void TerrainGrass::UpdateBenders(float_t dt, const SR_MATH_NS::FVector3& terrainOrigin) {
        SR_TRACY_ZONE;

        auto&& candidates = gTerrainGrass.candidates;
        candidates.clear();

        const SR_MATH_NS::FVector3 observer = m_lastObserverPosition + terrainOrigin;
        const float_t maxDistanceSq = m_bendMaxDistance * m_bendMaxDistance;
        const float_t spacing = std::max(0.05f, m_trailSpacing);

        const auto distanceSqToObserver = [&](const SR_MATH_NS::FVector3& point) {
            const SR_MATH_NS::FVector3 delta = point - observer;
            return delta.Dot(delta);
        };

        const auto flatDirection = [](const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to) {
            SR_MATH_NS::FVector3 direction = to - from;
            direction.y = 0.f;
            const float_t length = direction.Length();
            return length > 1e-4f ? direction / length : SR_MATH_NS::FVector3(0.f);
        };

        for (auto&& [pOwner, trail] : m_trails) {
            trail.isOwnerAlive = false;
        }

        /// ---- живые объекты
        for (auto&& pBender : TerrainGrassBender::GetActiveBenders()) {
            const SR_MATH_NS::FVector3 position = pBender->GetBendPosition();
            const float_t radius = pBender->GetRadius();
            const float_t strength = pBender->GetStrength();

            if (radius <= 0.f || strength <= 0.f) {
                continue;
            }

            SR_MATH_NS::FVector3 direction(0.f);

            if (pBender->IsTrailEnabled()) {
                auto&& trail = m_trails[pBender];
                trail.isOwnerAlive = true;
                trail.duration = std::max(0.1f, pBender->GetTrailDuration());
                trail.maxLength = std::max(0.f, pBender->GetTrailLength());

                /// точки следа неподвижны: новая добавляется только когда объект отошёл на spacing
                if (trail.points.empty() || (position - trail.points.back().position).Length() >= spacing) {
                    trail.points.emplace_back(TrailPoint {
                        .position = position,
                        .direction = trail.points.empty() ? SR_MATH_NS::FVector3(0.f) : flatDirection(trail.points.back().position, position),
                        .radius = radius,
                        .strength = strength,
                        .age = 0.f
                    });
                }

                if (trail.points.size() > 1) {
                    direction = trail.points.back().direction;
                }
            }

            const float_t distanceSq = distanceSqToObserver(position);
            if (distanceSq <= maxDistanceSq) {
                /// живые объекты всегда важнее следов
                candidates.emplace_back(TerrainGrassThreadLocal::Candidate {
                    .data = TerrainGrassBenderGPU { .position = position, .radius = radius, .direction = direction, .strength = strength },
                    .priority = 1000000.f - distanceSq
                });
            }
        }

        /// ---- следы: старение, обрезка по длине
        for (auto pIt = m_trails.begin(); pIt != m_trails.end(); ) {
            auto&& trail = pIt->second;
            auto&& points = trail.points;

            for (auto&& point : points) {
                point.age += dt;
            }

            /// угасшие точки в начале следа
            size_t firstAlive = 0;
            while (firstAlive < points.size() && points[firstAlive].age >= trail.duration) {
                ++firstAlive;
            }

            /// обрезка по длине, считая от самой новой точки
            if (trail.maxLength > 0.f && points.size() > 1) {
                float_t length = 0.f;
                for (size_t i = points.size() - 1; i > firstAlive; --i) {
                    length += (points[i].position - points[i - 1].position).Length();
                    if (length > trail.maxLength) {
                        firstAlive = std::max(firstAlive, i);
                        break;
                    }
                }
            }

            if (firstAlive > 0) {
                points.erase(points.begin(), points.begin() + static_cast<std::ptrdiff_t>(firstAlive));
            }

            if (points.empty() && !trail.isOwnerAlive) {
                pIt = m_trails.erase(pIt);
                continue;
            }

            for (auto&& point : points) {
                /// трава распрямляется быстро в начале и медленно в конце
                const float_t life = 1.f - point.age / trail.duration;
                const float_t strength = point.strength * life * life * 0.85f;
                if (strength <= 0.01f) {
                    continue;
                }

                const float_t distanceSq = distanceSqToObserver(point.position);
                if (distanceSq > maxDistanceSq) {
                    continue;
                }

                candidates.emplace_back(TerrainGrassThreadLocal::Candidate {
                    .data = TerrainGrassBenderGPU { .position = point.position, .radius = point.radius, .direction = point.direction, .strength = strength },
                    .priority = strength * 1000.f - std::sqrt(distanceSq)
                });
            }

            ++pIt;
        }

        const size_t count = std::min<size_t>(candidates.size(), SR_TERRAIN_GRASS_MAX_BENDERS);
        if (count < candidates.size()) {
            std::partial_sort(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>(count), candidates.end(),
                [](const TerrainGrassThreadLocal::Candidate& left, const TerrainGrassThreadLocal::Candidate& right)
            {
                return left.priority > right.priority;
            });
        }

        m_benderData.clear();
        for (size_t i = 0; i < count; ++i) {
            m_benderData.emplace_back(candidates[i].data);
        }

        if (m_pBenders) {
            m_pBenders->SetBenders(m_benderData);
        }
    }

    void TerrainGrass::UpdateLeader() {
        if (!m_pBatch) {
            return;
        }

        if (!m_pLeader || !m_pLeader->IsActive() || !m_pLeader->IsRenderObjectRegistered()) {
            if (m_pLeader) {
                m_pLeader->SetLeader(false);
                m_pLeader = nullptr;
            }

            for (auto&& pRenderer : m_renderers) {
                if (!pRenderer || !pRenderer->IsActive() || !pRenderer->TryGetRenderScene()) {
                    continue;
                }

                auto&& pMaterial = pRenderer->GetMaterial();
                if (pMaterial && !pMaterial->IsValid()) {
                    continue;
                }

                pRenderer->SetLeader(true);
                if (pRenderer->IsRenderObjectRegistered()) {
                    m_pLeader = pRenderer;
                    break;
                }
                pRenderer->SetLeader(false);
            }

            m_pBatch->SetLeader(m_pLeader.Get());
        }

        /// SSBO текущего кадра (приминающие точки, положения чанков) заливаются при обновлении uniform'ов ведущего
        if (m_pLeader) {
            m_pLeader->MarkUniformsDirty();
        }
    }

    TerrainGrass::Result TerrainGrass::Generate(const Settings& settings, Task&& task) {
        SR_TRACY_ZONE;

        Result result;
        result.generation = task.generation;
        result.pRenderer = task.pRenderer;

        if (!task.pMesh) {
            return result;
        }

        const auto& mesh = task.pMesh->data;
        const auto& positions = mesh.positions;
        const auto& normals = mesh.normals;
        const auto& indices = mesh.indices;
        const bool hasNormals = normals.size() == positions.size();
        const bool hasMaxEdge = mesh.maxEdgeLength > 0.f;
        const bool hasBounds = mesh.bounds.max.x > mesh.bounds.min.x && mesh.bounds.max.z > mesh.bounds.min.z;
        const bool hasMaterials = mesh.materials.size() == positions.size() && !settings.allowedMaterials.empty();

        if (positions.empty() || indices.size() < 3 || settings.density <= 0.f) {
            return result;
        }

        const uint32_t seed = static_cast<uint32_t>(settings.seed) ^ static_cast<uint32_t>(settings.seed >> 32);

        /// Наклон считается от "вверх" чанка. Ячейки и 2D шум лежат в плоскости из двух осей мира,
        /// наименее совпадающих с "вверх" (для плоского мира - XZ). Оси мировые, поэтому шум соседних чанков совпадает.
        const SR_MATH_NS::FVector3 up = mesh.up;
        const SR_MATH_NS::FVector3 absUp = up.Abs();
        uint32_t axisU = 0;
        uint32_t axisV = 2;
        if (absUp.x > absUp.y && absUp.x > absUp.z) {
            axisU = 2;
            axisV = 1;
        }
        else if (absUp.z > absUp.y) {
            axisU = 0;
            axisV = 1;
        }
        /// Ось проекции кандидатов на поверхность
        const uint32_t axisW = 3 - axisU - axisV;

        /// ---- границы чанка, чтобы разложить травинки по ячейкам
        SR_MATH_NS::FVector3 boundsMin(SR_FLOAT_MAX);
        SR_MATH_NS::FVector3 boundsMax(-SR_FLOAT_MAX);
        for (auto&& position : positions) {
            boundsMin = SR_MATH_NS::FVector3(std::min(boundsMin.x, position.x), std::min(boundsMin.y, position.y), std::min(boundsMin.z, position.z));
            boundsMax = SR_MATH_NS::FVector3(std::max(boundsMax.x, position.x), std::max(boundsMax.y, position.y), std::max(boundsMax.z, position.z));
        }

        const float_t cellSize = settings.cellSize;
        const auto cellsX = static_cast<uint32_t>(std::max(1.f, std::ceil((boundsMax[axisU] - boundsMin[axisU]) / cellSize)));
        const auto cellsZ = static_cast<uint32_t>(std::max(1.f, std::ceil((boundsMax[axisV] - boundsMin[axisV]) / cellSize)));

        /// Временные буферы переиспользуются между вызовами (генерация идёт в одном потоке), чтобы не аллоцировать на каждый чанк
        auto&& raw = gTerrainGrass.raw;
        auto&& materialWeights = gTerrainGrass.materialWeights;

        raw.clear();
        raw.reserve(std::min<size_t>(indices.size() / 3 * 8, static_cast<size_t>(settings.maxInstancesPerChunk) * 2));

        const bool hasBlend = hasMaterials && mesh.materials2.size() == positions.size() && mesh.blends.size() == positions.size();

        const auto isAllowed = [&](uint32_t material) {
            return settings.allowedMaterials.find(material) != settings.allowedMaterials.end();
        };

        materialWeights.assign(positions.size(), 1.f);
        if (hasMaterials) {
            for (size_t i = 0; i < positions.size(); ++i) {
                const float_t weight1 = isAllowed(mesh.materials[i]) ? 1.f : 0.f;

                if (!hasBlend) {
                    materialWeights[i] = weight1;
                    continue;
                }

                const float_t weight2 = isAllowed(mesh.materials2[i]) ? 1.f : 0.f;
                const float_t blend = std::clamp(mesh.blends[i], 0.f, 1.f);

                materialWeights[i] = weight1 * (1.f - blend) + weight2 * blend;
            }
        }

        std::array<GrassNoiseCell, SR_GRASS_FBM_OCTAVES> fbmCells;
        GrassNoiseCell detailCell;

        /// Маска шума [0, 1]. Наклон и вес материала проверяются до неё - шум самая дорогая часть.
        const auto noiseMask = [&](const SR_MATH_NS::FVector3& worldPos) -> float_t {
            /// крупные поляны и проплешины
            float_t mask = 1.f;
            if (settings.noiseScale > 0.f) {
                const float_t n = GrassFbm(worldPos[axisU] * settings.noiseScale, worldPos[axisV] * settings.noiseScale, seed + 101U, fbmCells);
                mask = std::clamp((n - settings.noiseThreshold) * settings.noiseContrast + 0.5f, 0.f, 1.f);
            }

            /// мелкая неоднородность густоты внутри поляны
            if (settings.detailNoiseScale > 0.f && mask > 0.f) {
                const float_t d = GrassValueNoise(worldPos[axisU] * settings.detailNoiseScale, worldPos[axisV] * settings.detailNoiseScale, seed + 202U, detailCell);
                mask *= 0.55f + 0.45f * d;
            }

            return mask;
        };

        /// Шум крупнее треугольников (ячейка 1 / scale против maxEdgeLength), поэтому считается в вершинах
        /// и интерполируется по треугольнику, а не для каждой травинки.
        const bool hasNoise = settings.noiseScale > 0.f || settings.detailNoiseScale > 0.f;
        auto&& vertexNoise = gTerrainGrass.vertexNoise;
        if (hasNoise) {
            SR_TRACY_ZONE_N("Grass vertex noise");
            vertexNoise.resize(positions.size());
            for (size_t i = 0; i < positions.size(); ++i) {
                vertexNoise[i] = noiseMask(positions[i] + mesh.origin);
            }
        }

        {
            SR_TRACY_ZONE_N("Generate grass instances");
            SR_TRACY_ZONE_VALUE(static_cast<uint32_t>(indices.size() / 3));

            const float_t weightCutoff = settings.materialWeightDensity ? settings.materialWeightThreshold : std::max(settings.materialWeightThreshold, 0.5f);
            const float_t maxEdgeSq = mesh.maxEdgeLength * mesh.maxEdgeLength;

            const float_t instanceMaxDistance = settings.lod.maxDistance + settings.generationMargin;
            const float_t instanceMaxDistanceSq = instanceMaxDistance * instanceMaxDistance;
            const float_t triangleMaxDistance = instanceMaxDistance + std::max(0.f, mesh.maxEdgeLength);
            const float_t triangleMaxDistanceSq = triangleMaxDistance * triangleMaxDistance;
            const float_t triangleInsideDistance = std::max(0.f, instanceMaxDistance - std::max(0.f, mesh.maxEdgeLength));
            const float_t triangleInsideDistanceSq = triangleInsideDistance * triangleInsideDistance;
            const SR_MATH_NS::FVector3 localObserver = task.observer - mesh.origin;
            const bool applyDistanceLod = mesh.terrainLod > 0;

            /// Один кандидат на ячейку сетки кандидатов - плотность density на квадратный метр плоскости ячеек
            const float_t invCandidateStep = SR_SQRT(settings.density);
            const float_t candidateStep = 1.f / invCandidateStep;

            /// Ранг иерархический: в каждом блоке 2^L x 2^L ячеек ровно одна ячейка уровня >= L (выбрана среди ячеек
            /// уровня >= L - 1 четырёх дочерних блоков), её ранг в [4^-(L+1), 4^-L). Распределение ранга равномерное,
            /// но кандидаты с rank < 4^-L перебираются по одному на блок: у дальних LOD почти все кандидаты сетки
            /// отбрасывались по рангу уже после хешей, а их число растёт с площадью треугольника
            static constexpr uint32_t rankLevels = 8;
            const uint32_t rankSeed = seed + 303U;
            const auto rankLevelFraction = [](uint32_t level) -> float_t {
                return 1.f / static_cast<float_t>(1U << (2U * level));
            };
            /// Какая из четырёх дочерних частей блока уровня level содержит его ячейку следующего уровня
            const auto rankPick = [rankSeed](int32_t blockU, int32_t blockV, uint32_t level, uint32_t candidate) -> uint32_t {
                return GrassHash(blockU, blockV, static_cast<int32_t>(candidate * 16U + level), rankSeed) & 3U;
            };
            /// Уровень ячейки, если уже известно, что он не меньше minLevel
            const auto rankLevelOf = [&rankPick](int32_t cellU, int32_t cellV, uint32_t candidate, uint32_t minLevel) -> uint32_t {
                uint32_t level = minLevel;
                while (level < rankLevels) {
                    const uint32_t next = level + 1;
                    const auto child = static_cast<uint32_t>(((cellU >> level) & 1) | (((cellV >> level) & 1) << 1));
                    if (rankPick(cellU >> next, cellV >> next, next, candidate) != child) {
                        break;
                    }
                    level = next;
                }
                return level;
            };

            for (size_t t = 0; t + 2 < indices.size(); t += 3) {
                const uint32_t ia = indices[t + 0];
                const uint32_t ib = indices[t + 1];
                const uint32_t ic = indices[t + 2];

                if (ia >= positions.size() || ib >= positions.size() || ic >= positions.size()) SR_UNLIKELY_ATTRIBUTE {
                    continue;
                }

                const float_t weightA = materialWeights[ia];
                const float_t weightB = materialWeights[ib];
                const float_t weightC = materialWeights[ic];

                /// Без плотности по весу материала точка либо годится целиком, либо нет
                const float_t maxWeight = std::max(weightA, std::max(weightB, weightC));
                if (maxWeight < weightCutoff || maxWeight <= 0.f) {
                    continue;
                }

                const auto& a = positions[ia];
                const auto& b = positions[ib];
                const auto& c = positions[ic];

                if (hasMaxEdge) {
                    const SR_MATH_NS::FVector3 ab = b - a;
                    const SR_MATH_NS::FVector3 bc = c - b;
                    const SR_MATH_NS::FVector3 ca = a - c;
                    if (ab.Dot(ab) > maxEdgeSq || bc.Dot(bc) > maxEdgeSq || ca.Dot(ca) > maxEdgeSq) {
                        continue;
                    }
                }

                const SR_MATH_NS::FVector3 cross = (b - a).Cross(c - a);
                const float_t crossLength = cross.Length();
                if (crossLength <= 1e-8f) {
                    continue;
                }

                SR_MATH_NS::FVector3 faceNormal = cross / crossLength;

                /// Нормаль берётся строго по обходу треугольника - так же её считает ComputeSmoothNormals для рендера.
                /// Разворачивать её по сглаженным нормалям нельзя: на стыках чанков они считаются только по своей
                /// половине треугольников, и трава вырастала бы с нижней стороны поверхности.

                /// быстрый отказ для крутых и перевёрнутых треугольников
                const float_t faceUp = faceNormal.Dot(up);
                if (faceUp < settings.slopeMin - 0.1f) {
                    continue;
                }

                const float_t noiseA = hasNoise ? vertexNoise[ia] : 1.f;
                const float_t noiseB = hasNoise ? vertexNoise[ib] : 1.f;
                const float_t noiseC = hasNoise ? vertexNoise[ic] : 1.f;

                /// Верхняя оценка вероятности травинки на треугольнике: все множители маски плотности
                /// интерполируются или монотонны, поэтому в любой точке не больше значения по максимумам.
                const float_t maxAccept = (hasMaterials && settings.materialWeightDensity ? maxWeight : 1.f)
                    * GrassSmoothStep(settings.slopeMin, settings.slopeMax, faceUp + 0.1f)
                    * std::max(noiseA, std::max(noiseB, noiseC));
                if (maxAccept <= 0.f) {
                    continue;
                }

                const SR_MATH_NS::FVector3 center = (a + b + c) / 3.f + mesh.origin;

                /// Треугольник целиком дальше дальности травы - пропускаем. Треугольники marching cubes не больше вокселя (maxEdgeLength).
                const float_t centerDistanceSq = (center - task.observer).LengthSq();
                if (centerDistanceSq >= triangleMaxDistanceSq) {
                    continue;
                }
                /// Треугольник целиком ближе дальности травы - проверять каждую травинку не нужно
                const bool checkInstanceDistance = !hasMaxEdge || centerDistanceSq >= triangleInsideDistanceSq;

                /// Дальний чанк (LOD > 0): травинки, которые рендерер всё равно погасит по дистанции, не генерируются.
                /// Кривая берётся на (дистанция - generationMargin): пока наблюдатель не подошёл ближе запаса (а раньше
                /// сработает перегенерация по regenerateDistance или чанк заменится детальным), плотности хватает.
                /// Для LOD0 так не делается: там наблюдатель рядом и успевает уйти, пока задача в очереди
                float_t triangleKeep = 1.f;
                if (applyDistanceLod) {
                    const float_t nearest = std::max(0.f, SR_SQRT(centerDistanceSq) - std::max(0.f, mesh.maxEdgeLength) - settings.generationMargin);
                    triangleKeep = settings.lod.GetKeepFraction(nearest);
                    if (triangleKeep <= 0.f) {
                        continue;
                    }
                }
                /// Кандидаты - по сетке мировой плоскости ячеек, а не по треугольнику: положение и ранг травинки зависят
                /// только от ячейки, поэтому на чанках любого LOD она стоит на том же месте, меняется лишь высота посадки.
                /// Проекция уменьшает площадь склона в cos раз - на столько же больше кандидатов в ячейке склона
                const float_t projectedCos = std::abs(faceNormal[axisW]);
                if (projectedCos < 0.1f) {
                    continue;
                }
                const float_t slopeCandidates = std::min(1.f / projectedCos, 4.f);
                const auto candidatesPerCell = static_cast<uint32_t>(std::ceil(slopeCandidates));

                const float_t aU = a[axisU] + mesh.origin[axisU];
                const float_t aV = a[axisV] + mesh.origin[axisV];
                const float_t bU = b[axisU] + mesh.origin[axisU];
                const float_t bV = b[axisV] + mesh.origin[axisV];
                const float_t cU = c[axisU] + mesh.origin[axisU];
                const float_t cV = c[axisV] + mesh.origin[axisV];

                /// Барицентрика точки в плоскости ячеек
                const float_t e1U = bU - aU;
                const float_t e1V = bV - aV;
                const float_t e2U = cU - aU;
                const float_t e2V = cV - aV;
                const float_t projectedDenominator = e1U * e2V - e1V * e2U;
                if (std::abs(projectedDenominator) < 1e-12f) {
                    continue;
                }
                const float_t invProjectedDenominator = 1.f / projectedDenominator;

                const auto minCellU = static_cast<int32_t>(std::floor(std::min({ aU, bU, cU }) * invCandidateStep));
                const auto minCellV = static_cast<int32_t>(std::floor(std::min({ aV, bV, cV }) * invCandidateStep));
                const auto maxCellU = static_cast<int32_t>(std::floor(std::max({ aU, bU, cU }) * invCandidateStep));
                const auto maxCellV = static_cast<int32_t>(std::floor(std::max({ aV, bV, cV }) * invCandidateStep));

                /// Все кандидаты с rank < triangleKeep - в ячейках уровня >= rankLevel
                uint32_t rankLevel = 0;
                while (applyDistanceLod && rankLevel < rankLevels && rankLevelFraction(rankLevel + 1) >= triangleKeep) {
                    ++rankLevel;
                }

                const int32_t minBlockU = minCellU >> rankLevel;
                const int32_t minBlockV = minCellV >> rankLevel;
                const int32_t maxBlockU = maxCellU >> rankLevel;
                const int32_t maxBlockV = maxCellV >> rankLevel;
                const auto blocksU = static_cast<uint64_t>(maxBlockU - minBlockU + 1);
                const auto blocksV = static_cast<uint64_t>(maxBlockV - minBlockV + 1);
                /// Испорченный треугольник огромного размера
                if (blocksU * blocksV * candidatesPerCell > (1ull << 20)) {
                    continue;
                }

                /// Диапазон по U, где треугольник пересекает полосу [vLow, vHigh] плоскости ячеек
                const std::array<float_t, 3> cornersU = { aU, bU, cU };
                const std::array<float_t, 3> cornersV = { aV, bV, cV };
                const auto clipRow = [&cornersU, &cornersV](float_t vLow, float_t vHigh, float_t& uLow, float_t& uHigh) -> bool {
                    uLow = SR_FLOAT_MAX;
                    uHigh = -SR_FLOAT_MAX;

                    for (uint32_t k = 0; k < 3; ++k) {
                        const float_t u0 = cornersU[k];
                        const float_t v0 = cornersV[k];
                        const float_t u1 = cornersU[(k + 1) % 3];
                        const float_t v1 = cornersV[(k + 1) % 3];

                        if (v0 >= vLow && v0 <= vHigh) {
                            uLow = std::min(uLow, u0);
                            uHigh = std::max(uHigh, u0);
                        }

                        if ((v0 < vLow) != (v1 < vLow)) {
                            const float_t edgeU = u0 + (u1 - u0) * (vLow - v0) / (v1 - v0);
                            uLow = std::min(uLow, edgeU);
                            uHigh = std::max(uHigh, edgeU);
                        }

                        if ((v0 < vHigh) != (v1 < vHigh)) {
                            const float_t edgeU = u0 + (u1 - u0) * (vHigh - v0) / (v1 - v0);
                            uLow = std::min(uLow, edgeU);
                            uHigh = std::max(uHigh, edgeU);
                        }
                    }

                    return uLow <= uHigh;
                };

                /// Блоки, не задевающие треугольник в своей полосе, пропускаются до хешей: в рамке треугольника
                /// около половины ячеек лежит вне него. Запас больше погрешности float в мировых координатах,
                /// чтобы не потерять кандидата, который барицентрика признала бы лежащим на ребре
                const int32_t blockCells = 1 << rankLevel;
                const float_t rowMargin = candidateStep * 0.5f;

                for (int32_t blockV = minBlockV; blockV <= maxBlockV; ++blockV) {
                    const float_t rowLow = static_cast<float_t>(blockV * blockCells) * candidateStep - rowMargin;
                    const float_t rowHigh = static_cast<float_t>((blockV + 1) * blockCells) * candidateStep + rowMargin;

                    float_t rowMinU = 0.f;
                    float_t rowMaxU = 0.f;
                    if (!clipRow(rowLow, rowHigh, rowMinU, rowMaxU)) {
                        continue;
                    }

                    const int32_t firstBlockU = std::max(minBlockU, static_cast<int32_t>(std::floor((rowMinU - rowMargin) * invCandidateStep)) >> rankLevel);
                    const int32_t lastBlockU = std::min(maxBlockU, static_cast<int32_t>(std::floor((rowMaxU + rowMargin) * invCandidateStep)) >> rankLevel);

                    for (int32_t blockU = firstBlockU; blockU <= lastBlockU; ++blockU) {
                        for (uint32_t candidate = 0; candidate < candidatesPerCell; ++candidate) {
                            /// Спуск от блока к его ячейке уровня >= rankLevel
                            int32_t cellU = blockU;
                            int32_t cellV = blockV;
                            for (uint32_t level = rankLevel; level > 0; --level) {
                                const uint32_t pick = rankPick(cellU, cellV, level, candidate);
                                cellU = cellU * 2 + static_cast<int32_t>(pick & 1U);
                                cellV = cellV * 2 + static_cast<int32_t>(pick >> 1U);
                            }

                            if (cellU < minCellU || cellU > maxCellU || cellV < minCellV || cellV > maxCellV) {
                                continue;
                            }

                            const uint32_t h0 = GrassHash(cellU, cellV, static_cast<int32_t>(candidate), seed);
                            const uint32_t h1 = GrassHash(h0 ^ 0x68E31DA4U);

                            /// Случайная точка ячейки, спроецированная на треугольник вдоль третьей оси мира.
                            /// Проверяется первой: отсекает больше всего кандидатов и требует только два хеша
                            const float_t pointU = (static_cast<float_t>(cellU) + GrassToFloat(h0)) * candidateStep - aU;
                            const float_t pointV = (static_cast<float_t>(cellV) + GrassToFloat(h1)) * candidateStep - aV;
                            const float_t u = (pointU * e2V - pointV * e2U) * invProjectedDenominator;
                            const float_t v = (e1U * pointV - e1V * pointU) * invProjectedDenominator;
                            const float_t w = 1.f - u - v;
                            if (u < 0.f || v < 0.f || w < 0.f) {
                                continue;
                            }

                            /// Последний кандидат склона - с долей вероятности
                            if (static_cast<float_t>(candidate) + 1.f > slopeCandidates
                                && GrassToFloat(GrassHash(h0 ^ 0xA511E9B3U)) >= slopeCandidates - static_cast<float_t>(candidate))
                            {
                                continue;
                            }

                            const uint32_t h2 = GrassHash(h1 ^ 0xB5297A4DU);
                            const float_t threshold = GrassToFloat(h2);
                            if (threshold >= maxAccept) {
                                continue;
                            }

                            /// ранг считается до позиции: на дальних чанках большая часть кандидатов отбрасывается по нему сразу
                            const uint32_t h3 = GrassHash(h2 ^ 0x1B56C4E9U);
                            const uint32_t cellRankLevel = rankLevelOf(cellU, cellV, candidate, rankLevel);
                            const float_t rankHigh = rankLevelFraction(cellRankLevel);
                            const float_t rankLow = cellRankLevel < rankLevels ? rankLevelFraction(cellRankLevel + 1) : 0.f;
                            const float_t rank = rankLow + (rankHigh - rankLow) * GrassToFloat(h3);
                            if (applyDistanceLod && rank >= triangleKeep) {
                                continue;
                            }

                            const SR_MATH_NS::FVector3 position = a * w + b * u + c * v;

                            if (hasBounds && (
                                position.x < mesh.bounds.min.x || position.x > mesh.bounds.max.x ||
                                position.y < mesh.bounds.min.y || position.y > mesh.bounds.max.y ||
                                position.z < mesh.bounds.min.z || position.z > mesh.bounds.max.z))
                            {
                                continue;
                            }

                            /// Дальше дальности травы (с запасом generationMargin на движение) травинка никогда не будет видна.
                            /// Отбор по LOD-кривой здесь не делается: при движении наблюдателя вблизи становилось бы редко,
                            /// плотность по дистанции применяет рендерер при отрисовке.
                            if (checkInstanceDistance && (position - localObserver).LengthSq() >= instanceMaxDistanceSq) {
                                continue;
                            }

                            if (applyDistanceLod) {
                                const float_t distance = std::max(0.f, (position - localObserver).Length() - settings.generationMargin);
                                if (rank >= settings.lod.GetKeepFraction(distance)) {
                                    continue;
                                }
                            }

                            /// вес материала в точке травинки
                            float_t materialFactor = 1.f;
                            if (hasMaterials) {
                                const float_t weight = weightA * w + weightB * u + weightC * v;
                                if (weight < weightCutoff || weight <= 0.f) {
                                    continue;
                                }
                                materialFactor = settings.materialWeightDensity ? weight : 1.f;
                            }

                            SR_MATH_NS::FVector3 normal = faceNormal;
                            if (hasNormals) {
                                normal = normals[ia] * w + normals[ib] * u + normals[ic] * v;
                                const float_t lenSq = normal.Dot(normal);

                                if (lenSq > 1e-6f) {
                                    const float_t invLen = 1.f / SR_SQRT(lenSq);
                                    const auto normalized = normal * invLen;
                                    normal = normalized.Dot(faceNormal) > 0.5f ? normalized : faceNormal;
                                }
                                else {
                                    normal = faceNormal;
                                }
                            }

                            /// отбор по маске плотности - на склонах и проплешинах травинки исчезают плавно, а не порогом.
                            /// Для наклона берётся худшая из нормалей, чтобы трава не лезла на стены через сглаживание.
                            const float_t noise = noiseA * w + noiseB * u + noiseC * v;
                            if (threshold >= materialFactor * noise * GrassSmoothStep(settings.slopeMin, settings.slopeMax, std::min(normal.Dot(up), faceUp + 0.1f))) {
                                continue;
                            }

                            const auto cellX = std::min(cellsX - 1, static_cast<uint32_t>(std::max(0.f, (position[axisU] - boundsMin[axisU]) / cellSize)));
                            const auto cellZ = std::min(cellsZ - 1, static_cast<uint32_t>(std::max(0.f, (position[axisV] - boundsMin[axisV]) / cellSize)));

                            TerrainGrassThreadLocal::RawInstance& instance = raw.emplace_back();
                            instance.instance.position = position;
                            instance.instance.normal = normal;
                            instance.instance.rank = rank;
                            instance.instance.random = GrassToFloat(GrassHash(h3 ^ 0x2C1B3C6DU));
                            instance.cell = cellZ * cellsX + cellX;
                        }
                    }
                }
            }
        }

        if (raw.empty()) {
            return result;
        }

        /// Лимит отбрасывает самые дальние от наблюдателя травинки. Срезать по rank нельзя: плотность вблизи
        /// падала бы и скакала при каждой перегенерации (выглядит как задвоение). Порядок обхода треугольников
        /// тоже не подходит - часть чанка оставалась бы без травы.
        if (settings.maxInstancesPerChunk > 0 && raw.size() > settings.maxInstancesPerChunk) {
            SR_TRACY_ZONE_N("Cull grass instances by distance");
            const SR_MATH_NS::FVector3 observer = task.observer - mesh.origin;
            std::nth_element(raw.begin(), raw.begin() + settings.maxInstancesPerChunk, raw.end(),
                [&observer](const TerrainGrassThreadLocal::RawInstance& left, const TerrainGrassThreadLocal::RawInstance& right)
            {
                return (left.instance.position - observer).LengthSq() < (right.instance.position - observer).LengthSq();
            });
            raw.resize(settings.maxInstancesPerChunk);
            result.isTruncated = true;
        }

        /// ---- сортировка: ячейка -> корзина rank. Так любой LOD ячейки становится одним непрерывным диапазоном.
        const auto bucketOf = [](float_t rank) {
            return std::min(SR_TERRAIN_GRASS_RANK_BUCKETS - 1, static_cast<uint32_t>(rank * static_cast<float_t>(SR_TERRAIN_GRASS_RANK_BUCKETS)));
        };

        /// Рендерер рисует префикс ячейки с точностью до корзины, порядок внутри корзины не важен -
        /// поэтому вместо сортировки сравнением раскладываем подсчётом по ключу (ячейка, корзина).
        const uint32_t cellsCount = cellsX * cellsZ;
        auto&& offsets = gTerrainGrass.offsets;
        offsets.assign(static_cast<size_t>(cellsCount) * SR_TERRAIN_GRASS_RANK_BUCKETS + 1, 0U);

        {
            SR_TRACY_ZONE_N("Sort grass instances by cell and rank");

            for (auto&& instance : raw) {
                instance.cell = instance.cell * SR_TERRAIN_GRASS_RANK_BUCKETS + bucketOf(instance.instance.rank);
                ++offsets[instance.cell + 1];
            }

            for (size_t i = 1; i < offsets.size(); ++i) {
                offsets[i] += offsets[i - 1];
            }

            result.instances.resize(raw.size());

            auto&& cursors = gTerrainGrass.cursors;
            cursors.assign(offsets.begin(), offsets.end() - 1);
            for (auto&& instance : raw) {
                result.instances[cursors[instance.cell]++] = instance.instance;
            }
        }

        {
            SR_TRACY_ZONE_N("Grass instance variation");

            const auto toUNorm8 = [](float_t value) -> uint8_t {
                return static_cast<uint8_t>(std::clamp(value, 0.f, 1.f) * 255.f + 0.5f);
            };

            /// После раскладки по ячейкам соседние травинки идут подряд, и ячейки шума почти всегда берутся из кеша
            GrassNoiseCell dryCell;
            GrassNoiseCell colorCell;
            const float_t invClumpSize = 1.f / settings.clumpSize;

            for (auto&& instance : result.instances) {
                const float_t planeU = instance.position[axisU] + mesh.origin[axisU];
                const float_t planeV = instance.position[axisV] + mesh.origin[axisV];

                const auto clumpU = static_cast<int32_t>(std::floor(planeU * invClumpSize));
                const auto clumpV = static_cast<int32_t>(std::floor(planeV * invClumpSize));
                const uint32_t clumpHash = GrassHash(clumpU, clumpV, 0, seed + 404U);

                instance.variation[0] = toUNorm8(GrassToFloat(clumpHash));
                instance.variation[1] = toUNorm8(GrassToFloat(GrassHash(clumpHash ^ 0x3C6EF372U)));
                instance.variation[2] = toUNorm8(GrassValueNoise(planeU * settings.dryNoiseScale, planeV * settings.dryNoiseScale, seed + 505U, dryCell));
                instance.variation[3] = toUNorm8(GrassValueNoise(planeU * settings.colorNoiseScale, planeV * settings.colorNoiseScale, seed + 606U, colorCell));
            }
        }

        {
            SR_TRACY_ZONE_N("Fill grass cells");

            uint32_t usedCells = 0;
            for (uint32_t cellIndex = 0; cellIndex < cellsCount; ++cellIndex) {
                usedCells += offsets[cellIndex * SR_TERRAIN_GRASS_RANK_BUCKETS] != offsets[(cellIndex + 1) * SR_TERRAIN_GRASS_RANK_BUCKETS] ? 1 : 0;
            }
            result.cells.reserve(usedCells);

            for (uint32_t cellIndex = 0; cellIndex < cellsCount; ++cellIndex) {
                const uint32_t begin = offsets[cellIndex * SR_TERRAIN_GRASS_RANK_BUCKETS];
                const uint32_t end = offsets[(cellIndex + 1) * SR_TERRAIN_GRASS_RANK_BUCKETS];
                if (begin == end) {
                    continue;
                }

                TerrainGrassCell cell;
                cell.start = begin;
                cell.bounds = SR_MATH_NS::AABB(SR_MATH_NS::FVector3(SR_FLOAT_MAX), SR_MATH_NS::FVector3(-SR_FLOAT_MAX));

                for (uint32_t i = 0; i < SR_TERRAIN_GRASS_RANK_BUCKETS; ++i) {
                    cell.cumulative[i] = offsets[cellIndex * SR_TERRAIN_GRASS_RANK_BUCKETS + i + 1] - begin;
                }

                for (uint32_t i = begin; i < end; ++i) {
                    const SR_MATH_NS::FVector3 worldPos = result.instances[i].position + mesh.origin;
                    cell.bounds.min = SR_MATH_NS::FVector3(std::min(cell.bounds.min.x, worldPos.x), std::min(cell.bounds.min.y, worldPos.y), std::min(cell.bounds.min.z, worldPos.z));
                    cell.bounds.max = SR_MATH_NS::FVector3(std::max(cell.bounds.max.x, worldPos.x), std::max(cell.bounds.max.y, worldPos.y), std::max(cell.bounds.max.z, worldPos.z));
                }

                /// запас на высоту травинок и изгиб ветром, иначе верхушки отсекались бы фрустумом
                /// по оси "вверх" запас больше (высота травинки), направление "вверх" может быть любым
                const SR_MATH_NS::FVector3 margin = SR_MATH_NS::FVector3(1.5f) + absUp * 0.5f;
                cell.bounds.min -= margin;
                cell.bounds.max += margin;

                result.cells.emplace_back(cell);
            }
        }

        return result;
    }
}

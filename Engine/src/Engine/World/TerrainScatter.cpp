//
// Created by Monika on 28.11.2026.
//

#include <Engine/World/TerrainScatter.h>
#include <Engine/World/Terrain.h>

#include <Utils/Platform/Platform.h>
#include <Utils/FileSystem/PathDataAccessor.h>
#include <Utils/Math/DeterministicMath.h>

#include <Codegen/TerrainScatter.generated.hpp>

namespace SR_CORE_NS {
    /// Ключ ячейки сетки кандидатов: по 21 биту на ось (±10^6 ячеек)
    static uint64_t TerrainScatterCellKey(int32_t x, int32_t y, int32_t z) noexcept {
        static constexpr uint64_t mask = (1ULL << 21U) - 1ULL;
        return (static_cast<uint64_t>(x) & mask) | ((static_cast<uint64_t>(y) & mask) << 21U) | ((static_cast<uint64_t>(z) & mask) << 42U);
    }

    static uint64_t TerrainScatterHashCombine(uint64_t hash, uint64_t value) noexcept {
        return hash ^ (value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U));
    }

    /// FNV-1a по байтам имени: значение должно совпадать на всех платформах
    static uint64_t TerrainScatterLayerKey(SR_UTILS_NS::StringAtom name, uint32_t layerIndex) noexcept {
        const SR_UTILS_NS::StringView view = name.ToStringView();
        if (view.empty()) {
            return TerrainScatterHashCombine(0x1A7E4ULL, layerIndex);
        }
        return SR_UTILS_NS::FNV1AAppendBytes(SR_UTILS_NS::SR_FNV_OFFSET_BASIS, reinterpret_cast<const unsigned char*>(view.data()), view.size());
    }

    static TerrainScatterInstanceGPU TerrainScatterToGPU(const TerrainScatterInstance& instance) noexcept {
        TerrainScatterInstanceGPU gpu;
        gpu.row0 = SR_MATH_NS::FVector4(instance.axisX.x, instance.axisY.x, instance.axisZ.x, instance.position.x);
        gpu.row1 = SR_MATH_NS::FVector4(instance.axisX.y, instance.axisY.y, instance.axisZ.y, instance.position.y);
        gpu.row2 = SR_MATH_NS::FVector4(instance.axisX.z, instance.axisY.z, instance.axisZ.z, instance.position.z);
        return gpu;
    }

    static TerrainScatterInstance TerrainScatterFromGPU(const TerrainScatterInstanceGPU& gpu, uint64_t id, uint16_t layer, uint16_t prototype) noexcept {
        TerrainScatterInstance instance;
        instance.id = id;
        instance.layer = layer;
        instance.prototype = prototype;
        instance.position = gpu.GetPosition();
        instance.axisX = SR_MATH_NS::FVector3(gpu.row0.x, gpu.row1.x, gpu.row2.x);
        instance.axisY = SR_MATH_NS::FVector3(gpu.row0.y, gpu.row1.y, gpu.row2.y);
        instance.axisZ = SR_MATH_NS::FVector3(gpu.row0.z, gpu.row1.z, gpu.row2.z);
        return instance;
    }

    static bool TerrainScatterIsInside(const SR_MATH_NS::FVector3& position, const SR_MATH_NS::FVector3& min, const SR_MATH_NS::FVector3& max) noexcept {
        return position.x >= min.x && position.y >= min.y && position.z >= min.z &&
               position.x < max.x && position.y < max.y && position.z < max.z;
    }

    /// Занятые точки чанка для проверки свободного радиуса (clearance) между объектами
    struct TerrainScatterClearanceGrid {
        struct Point {
            SR_MATH_NS::FVector3 position;
            float_t radius = 0.f;
            int32_t next = -1;
        };

        float_t cellSize = 1.f;
        SR_HTYPES_NS::FlatHashMap<uint64_t, int32_t> heads;
        SR_UTILS_NS::Vector<Point> points;

        SR_NODISCARD uint64_t KeyOf(const SR_MATH_NS::FVector3& position, int32_t dx, int32_t dy, int32_t dz) const noexcept {
            return TerrainScatterCellKey(
                static_cast<int32_t>(std::floor(position.x / cellSize)) + dx,
                static_cast<int32_t>(std::floor(position.y / cellSize)) + dy,
                static_cast<int32_t>(std::floor(position.z / cellSize)) + dz
            );
        }

        SR_NODISCARD bool IsFree(const SR_MATH_NS::FVector3& position, float_t radius) const {
            for (int32_t dx = -1; dx <= 1; ++dx) {
                for (int32_t dy = -1; dy <= 1; ++dy) {
                    for (int32_t dz = -1; dz <= 1; ++dz) {
                        auto&& pIt = heads.find(KeyOf(position, dx, dy, dz));
                        if (pIt == heads.end()) {
                            continue;
                        }
                        for (int32_t index = pIt->second; index >= 0; index = points[index].next) {
                            const float_t minDistance = radius + points[index].radius;
                            const SR_MATH_NS::FVector3 delta = points[index].position - position;
                            if (delta.Dot(delta) < minDistance * minDistance) {
                                return false;
                            }
                        }
                    }
                }
            }
            return true;
        }

        void Add(const SR_MATH_NS::FVector3& position, float_t radius) {
            const uint64_t key = KeyOf(position, 0, 0, 0);
            Point point;
            point.position = position;
            point.radius = radius;
            if (auto&& pIt = heads.find(key); pIt != heads.end()) {
                point.next = pIt->second;
                pIt->second = static_cast<int32_t>(points.size());
            }
            else {
                heads[key] = static_cast<int32_t>(points.size());
            }
            points.emplace_back(point);
        }
    };

    /// Кандидат слоя, прошедший правила. Зазор и лимит применяются к кандидатам в порядке hash, а не обхода треугольников
    struct TerrainScatterCandidate {
        SR_MATH_NS::FVector3 hit;
        SR_MATH_NS::FVector3 up;
        SR_MATH_NS::FVector3 normal;
        uint32_t hash = 0;
        uint64_t cellKey = 0;
    };

    struct TerrainScatterLayerPass {
        uint32_t layerIndex = 0;
        float_t spacing = 1.f;
        float_t invSpacing = 1.f;
        uint32_t seed = 0;
        SR_HTYPES_NS::FlatHashSet<uint64_t> resolvedCells;
        SR_UTILS_NS::Vector<TerrainScatterCandidate> candidates;

        /// Хеши последнего столбца ячеек: соседние треугольники обычно лежат в одном столбце
        bool hasColumn = false;
        int32_t columnU = 0;
        int32_t columnW = 0;
        uint32_t columnHash = 0;
        SR_MATH_NS::FVector3 columnFraction;
    };

    /// Буферы переиспользуются между задачами: у каждого TerrainScatter свой поток генерации
    struct TerrainScatterThreadLocal {
        SR_UTILS_NS::Vector<TerrainScatterLayerPass> passes;
    };

    static SR_THREAD_LOCAL TerrainScatterThreadLocal gTerrainScatter;

    /// ----------------------------------------------------------------------------------------------------------------

    TerrainScatterPrototype::TerrainScatterPrototype() { }

    float_t TerrainScatterPrototype::GetMaxDistance() const noexcept {
        float_t distance = 0.f;
        for (auto&& lod : m_lods) {
            distance = std::max(distance, lod.maxDistance);
        }
        return distance;
    }

    TerrainScatterLayer::TerrainScatterLayer() { }

    /// ----------------------------------------------------------------------------------------------------------------

    TerrainScatter::TerrainScatter() { }

    TerrainScatter::~TerrainScatter() {
        StopWorker();
    }

    void TerrainScatter::StartWorker() {
        SR_TRACY_ZONE;

        if (m_worker) {
            return;
        }

        m_stopWorker = false;

        if (!SR_HTYPES_NS::Thread::Factory::Instance().Create(m_worker, "Terrain scatter", &TerrainScatter::WorkerStep, this)) {
            SR_ERROR("TerrainScatter::StartWorker() : failed to create thread!");
            m_worker = nullptr;
            return;
        }
    }

    void TerrainScatter::StopWorker() {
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

    bool TerrainScatter::WorkerStep() {
        if (m_stopWorker) {
            return false;
        }

        Task task;
        bool hasTask = false;
        {
            std::lock_guard lock(m_queueMutex);
            if (!m_tasks.empty()) {
                /// Не FIFO: замена чанка ждёт объекты всей своей области, и при подлёте ближние чанки
                /// стояли бы за дальними, поставленными раньше
                const auto distanceSqToObserver = [this](const Task& item) {
                    const SR_MATH_NS::FVector3 closest(
                        std::clamp(m_queueObserver.x, item.boundsMin.x, item.boundsMax.x),
                        std::clamp(m_queueObserver.y, item.boundsMin.y, item.boundsMax.y),
                        std::clamp(m_queueObserver.z, item.boundsMin.z, item.boundsMax.z)
                    );
                    return (m_queueObserver - closest).LengthSq();
                };

                uint64_t best = 0;
                float_t bestDistanceSq = distanceSqToObserver(m_tasks[0]);
                for (uint64_t i = 1; i < m_tasks.size(); ++i) {
                    const float_t distanceSq = distanceSqToObserver(m_tasks[i]);
                    if (distanceSq < bestDistanceSq) {
                        best = i;
                        bestDistanceSq = distanceSq;
                    }
                }

                task = std::move(m_tasks[best]);
                m_tasks.erase(m_tasks.begin() + static_cast<int64_t>(best));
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

        Result result = Generate(*task.pSettings, task);

        std::lock_guard lock(m_queueMutex);
        if (m_stopWorker) {
            return false;
        }
        m_results.emplace_back(std::move(result));

        return true;
    }

    void TerrainScatter::Shutdown() {
        SR_TRACY_ZONE;

        StopWorker();
        DestroySlots();
        m_entries.clear();
        m_structureHash = 0;
        MarkInstancesChanged();
        m_totalInstances = 0;
        m_drawnInstances = 0;
    }

    void TerrainScatter::Regenerate() {
        m_isRegenerateRequested = true;
    }

    void TerrainScatter::MarkInstancesChanged() {
        m_isVisibleDirty = true;
        ++m_instancesRevision;
    }

    void TerrainScatter::FindInstances(SR_UTILS_NS::Vector<TerrainScatterInstance>& instances, const SR_MATH_NS::FVector3& min, const SR_MATH_NS::FVector3& max) const {
        SR_TRACY_ZONE;

        instances.clear();

        SR_UTILS_NS::Vector<uint32_t> overlapping;

        for (auto&& [pChunk, entry] : m_entries) {
            if (!entry.isVisible ||
                entry.bounds.max.x < min.x || entry.bounds.max.y < min.y || entry.bounds.max.z < min.z ||
                entry.bounds.min.x >= max.x || entry.bounds.min.y >= max.y || entry.bounds.min.z >= max.z
            ) {
                continue;
            }

            CollectOverlappingOverrides(entry.bounds, overlapping);

            for (auto&& group : entry.groups) {
                if (group.ids.size() != group.instances.size()) {
                    continue;
                }

                for (SR_UTILS_NS::SizeType i = 0; i < group.instances.size(); ++i) {
                    const SR_MATH_NS::FVector3 position = group.instances[i].GetPosition();
                    if (!TerrainScatterIsInside(position, min, max) || IsOverridden(position, group.ids[i], overlapping)) {
                        continue;
                    }

                    instances.emplace_back(TerrainScatterFromGPU(group.instances[i], group.ids[i], group.layer, group.prototype));
                }
            }
        }

        for (auto&& override : m_overrides) {
            for (auto&& instance : override.instances) {
                if (TerrainScatterIsInside(instance.position, min, max)) {
                    instances.emplace_back(instance);
                }
            }
        }
    }

    void TerrainScatter::SetOverride(const SR_MATH_NS::FVector3& min, const SR_MATH_NS::FVector3& max, const SR_UTILS_NS::Vector<TerrainScatterInstance>& instances) {
        SR_TRACY_ZONE;

        Override* pOverride = nullptr;
        for (auto&& override : m_overrides) {
            if (SR_EQUALS(override.min, min) && SR_EQUALS(override.max, max)) {
                pOverride = &override;
                break;
            }
        }

        if (!pOverride) {
            pOverride = &m_overrides.emplace_back();
            pOverride->min = min;
            pOverride->max = max;
        }

        pOverride->instances = instances;

        RebuildOverrideIds();
        MarkInstancesChanged();
    }

    void TerrainScatter::RemoveOverride(const SR_MATH_NS::FVector3& min, const SR_MATH_NS::FVector3& max) {
        for (SR_UTILS_NS::SizeType i = 0; i < m_overrides.size(); ++i) {
            if (SR_EQUALS(m_overrides[i].min, min) && SR_EQUALS(m_overrides[i].max, max)) {
                m_overrides.erase(m_overrides.begin() + static_cast<int64_t>(i));
                RebuildOverrideIds();
                MarkInstancesChanged();
                return;
            }
        }
    }

    void TerrainScatter::ClearOverrides() {
        if (m_overrides.empty()) {
            return;
        }

        m_overrides.clear();
        m_overrideIds.clear();
        MarkInstancesChanged();
    }

    int32_t TerrainScatter::FindLayer(SR_UTILS_NS::StringAtom name) const {
        for (uint32_t i = 0; i < m_layers.size(); ++i) {
            if (m_layers[i] && m_layers[i]->GetName() == name) {
                return static_cast<int32_t>(i);
            }
        }
        return -1;
    }

    int32_t TerrainScatter::FindPrototype(int32_t layer, SR_UTILS_NS::StringAtom name) const {
        const uint32_t layerIndex = static_cast<uint32_t>(layer);
        if (layer < 0 || layerIndex >= m_layers.size() || !m_layers[layerIndex]) {
            return -1;
        }

        auto&& prototypes = m_layers[layerIndex]->GetPrototypes();
        for (uint32_t i = 0; i < prototypes.size(); ++i) {
            if (prototypes[i] && prototypes[i]->GetName() == name) {
                return static_cast<int32_t>(i);
            }
        }
        return -1;
    }

    SR_UTILS_NS::StringAtom TerrainScatter::GetLayerName(int32_t layer) const {
        const uint32_t layerIndex = static_cast<uint32_t>(layer);
        if (layer < 0 || layerIndex >= m_layers.size() || !m_layers[layerIndex]) {
            return SR_UTILS_NS::StringAtom();
        }
        return m_layers[layerIndex]->GetName();
    }

    SR_UTILS_NS::StringAtom TerrainScatter::GetPrototypeName(int32_t layer, int32_t prototype) const {
        auto&& pPrototype = FindPrototypePtr(layer, prototype);
        return pPrototype ? pPrototype->GetName() : SR_UTILS_NS::StringAtom();
    }

    TerrainScatterInstance TerrainScatter::ChangePrototype(const TerrainScatterInstance& instance, int32_t prototype) const {
        auto&& pOld = FindPrototypePtr(instance.layer, instance.prototype);
        auto&& pNew = FindPrototypePtr(instance.layer, prototype);
        const float_t scale = instance.axisY.Length();
        if (!pOld || !pNew || pOld->GetScale() <= 0.f || scale <= 0.f) {
            return instance;
        }

        const SR_MATH_NS::FVector3 up = instance.axisY / scale;
        const float_t newScale = scale / pOld->GetScale() * pNew->GetScale();
        const float_t ratio = newScale / scale;
        const SR_MATH_NS::FVector3 base = instance.position - up * (pOld->GetVerticalOffset() * scale);

        TerrainScatterInstance result = instance;
        result.prototype = prototype;
        result.axisX = instance.axisX * ratio;
        result.axisY = instance.axisY * ratio;
        result.axisZ = instance.axisZ * ratio;
        result.position = base + up * (pNew->GetVerticalOffset() * newScale);
        return result;
    }

    const TerrainScatterPrototype* TerrainScatter::FindPrototypePtr(int32_t layer, int32_t prototype) const {
        const uint32_t layerIndex = static_cast<uint32_t>(layer);
        if (layer < 0 || layerIndex >= m_layers.size() || !m_layers[layerIndex]) {
            return nullptr;
        }

        auto&& prototypes = m_layers[layerIndex]->GetPrototypes();
        const uint32_t prototypeIndex = static_cast<uint32_t>(prototype);
        if (prototype < 0 || prototypeIndex >= prototypes.size() || !prototypes[prototypeIndex]) {
            return nullptr;
        }
        return prototypes[prototypeIndex].Get();
    }

    void TerrainScatter::CollectOverlappingOverrides(const SR_MATH_NS::AABB& bounds, SR_UTILS_NS::Vector<uint32_t>& overlapping) const {
        overlapping.clear();

        for (uint32_t i = 0; i < m_overrides.size(); ++i) {
            auto&& override = m_overrides[i];
            if (bounds.max.x < override.min.x || bounds.max.y < override.min.y || bounds.max.z < override.min.z ||
                bounds.min.x >= override.max.x || bounds.min.y >= override.max.y || bounds.min.z >= override.max.z
            ) {
                continue;
            }
            overlapping.emplace_back(i);
        }
    }

    bool TerrainScatter::IsOverridden(const SR_MATH_NS::FVector3& position, uint64_t id, const SR_UTILS_NS::Vector<uint32_t>& overlapping) const {
        if (m_overrideIds.count(id) > 0) {
            return true;
        }

        for (const uint32_t index : overlapping) {
            if (TerrainScatterIsInside(position, m_overrides[index].min, m_overrides[index].max)) {
                return true;
            }
        }

        return false;
    }

    void TerrainScatter::RebuildOverrideIds() {
        m_overrideIds.clear();
        for (auto&& override : m_overrides) {
            for (auto&& instance : override.instances) {
                m_overrideIds.insert(instance.id);
            }
        }
    }

    bool TerrainScatter::IsLodUsed(uint8_t lod) const {
        if (!m_enabled) {
            return false;
        }

        for (auto&& pLayer : m_layers) {
            if (pLayer && pLayer->IsEnabled() && lod <= pLayer->GetMaxTerrainLod() && !pLayer->GetPrototypes().empty()) {
                return true;
            }
        }

        return false;
    }

    TerrainScatter::SettingsPtr TerrainScatter::MakeSettings(const Terrain& terrain) const {
        SettingsPtr pSettings(new Settings());

        pSettings->isSphere = terrain.GetShape() == TerrainShape::Sphere;
        pSettings->sphereCenter = terrain.GetSphereCenter();
        pSettings->maxInstancesPerChunk = m_maxInstancesPerChunk;

        for (uint32_t layerIndex = 0; layerIndex < m_layers.size(); ++layerIndex) {
            auto&& pLayer = m_layers[layerIndex];
            LayerSnapshot& layer = pSettings->layers.emplace_back();
            if (!pLayer) {
                continue; /// индексы слоёв должны совпадать с m_layers
            }

            layer.enabled = pLayer->IsEnabled();
            layer.interactive = pLayer->IsInteractive();
            layer.key = TerrainScatterLayerKey(pLayer->GetName(), layerIndex);
            layer.spacing = std::max(0.25f, pLayer->GetSpacing());
            layer.density = std::clamp(pLayer->GetDensity(), 0.f, 1.f);
            layer.seed = static_cast<uint32_t>(pLayer->GetSeed());
            layer.maxTerrainLod = pLayer->GetMaxTerrainLod();
            layer.clearance = std::max(0.f, pLayer->GetClearance());
            layer.alignToNormal = std::clamp(pLayer->GetAlignToNormal(), 0.f, 1.f);
            layer.randomYaw = pLayer->IsRandomYaw();
            layer.scaleMin = std::max(0.001f, pLayer->GetScaleMin());
            layer.scaleMax = std::max(layer.scaleMin, pLayer->GetScaleMax());
            layer.embed = pLayer->GetEmbed();

            for (auto&& pRule : pLayer->GetRules()) {
                if (pRule && pRule->IsEnabled()) {
                    layer.rules.emplace_back(pRule);
                }
            }

            for (auto&& pPrototype : pLayer->GetPrototypes()) {
                PrototypeSnapshot& prototype = layer.prototypes.emplace_back();
                if (!pPrototype) {
                    continue;
                }
                prototype.weight = std::max(0.f, pPrototype->GetWeight());
                prototype.scale = pPrototype->GetScale();
                prototype.verticalOffset = pPrototype->GetVerticalOffset();
                layer.totalWeight += prototype.weight;
            }

            if (layer.enabled) {
                pSettings->maxClearance = std::max(pSettings->maxClearance, layer.clearance);
            }
        }

        return pSettings;
    }

    void TerrainScatter::OnChunkGenerated(Terrain& terrain, ITerrainChunk& chunk, const SourceMeshPtr& pMesh, uint8_t lod) {
        SR_TRACY_ZONE;

        if (!m_enabled) {
            return;
        }

        chunk.SetScatter(this);

        ChunkEntry& entry = m_entries[&chunk];
        entry.generation = ++m_generationCounter;

        {
            std::lock_guard lock(m_queueMutex);
            m_tasks.erase_if([&](const Task& task) { return task.pChunk == &chunk; });
        }

        if (!pMesh || pMesh->data.indices.empty() || !IsLodUsed(lod)) {
            /// Объектов у чанка нет - он сразу готов
            entry.groups.clear();
            entry.hasResult = true;
            MarkInstancesChanged();
            return;
        }

        /// Старые объекты (перегенерация того же чанка после деформации) остаются видимыми до результата
        StartWorker();

        if (!m_pFrameSettings) {
            m_pFrameSettings = MakeSettings(terrain);
        }

        Task task;
        task.generation = entry.generation;
        task.pChunk = &chunk;
        task.pMesh = pMesh;
        task.lod = lod;
        task.pSettings = m_pFrameSettings;
        /// std::clamp при выборе задачи требует min <= max
        const SR_MATH_NS::FVector3 boundsSize = pMesh->data.bounds.max - pMesh->data.bounds.min;
        task.boundsMin = pMesh->data.origin;
        task.boundsMax = pMesh->data.origin;
        if (boundsSize.x > 0.f && boundsSize.y > 0.f && boundsSize.z > 0.f) {
            task.boundsMin = pMesh->data.origin + pMesh->data.bounds.min;
            task.boundsMax = pMesh->data.origin + pMesh->data.bounds.max;
        }

        std::lock_guard lock(m_queueMutex);
        m_tasks.emplace_back(std::move(task));
    }

    void TerrainScatter::OnChunkDeactivated(ITerrainChunk& chunk) {
        {
            std::lock_guard lock(m_queueMutex);
            m_tasks.erase_if([&](const Task& task) { return task.pChunk == &chunk; });
        }

        /// Результаты в полёте отбросятся: записи чанка больше нет
        if (m_entries.erase(&chunk)) {
            MarkInstancesChanged();
        }
    }

    void TerrainScatter::SetChunkSuppressed(const ITerrainChunk& chunk, bool suppressed) {
        /// Записи нет - объектов у чанка нет. Запись удаляется в OnChunkDeactivated вместе с флагом
        if (auto&& pIt = m_entries.find(&chunk); pIt != m_entries.end()) {
            pIt->second.isSuppressed = suppressed;
        }
    }

    bool TerrainScatter::IsChunkReady(const ITerrainChunk& chunk) const {
        if (!m_enabled) {
            return true;
        }
        auto&& pIt = m_entries.find(&chunk);
        return pIt == m_entries.end() || pIt->second.hasResult;
    }

    TerrainScatter::Result TerrainScatter::Generate(const Settings& settings, const Task& task) {
        SR_TRACY_ZONE;

        Result result;
        result.generation = task.generation;
        result.pChunk = task.pChunk;

        auto&& mesh = task.pMesh->data;
        const uint64_t indicesCount = mesh.indices.size() - mesh.indices.size() % 3;

        /// Границы чанка в координатах террейна, полуоткрытые: кандидат на стыке достаётся одному чанку
        const SR_MATH_NS::FVector3 boundsSize = mesh.bounds.max - mesh.bounds.min;
        const bool hasBounds = boundsSize.x > 0.f && boundsSize.y > 0.f && boundsSize.z > 0.f;
        const SR_MATH_NS::FVector3 boundsMin = mesh.origin + mesh.bounds.min;
        const SR_MATH_NS::FVector3 boundsMax = mesh.origin + mesh.bounds.max;
        result.bounds = SR_MATH_NS::AABB(SR_MATH_NS::FVector3(SR_FLOAT_MAX), SR_MATH_NS::FVector3(-SR_FLOAT_MAX));

        const auto upAt = [&](const SR_MATH_NS::FVector3& position) -> SR_MATH_NS::FVector3 {
            if (!settings.isSphere) {
                return SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
            }
            const SR_MATH_NS::FVector3 direction = position - settings.sphereCenter;
            const float_t length = direction.Length();
            return length > 1e-4f ? direction / length : SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
        };

        const auto materialWeight = [&](uint32_t vertex, uint32_t material) -> float_t {
            float_t weight = 0.f;
            const float_t blend = vertex < mesh.blends.size() ? mesh.blends[vertex] : 0.f;
            if (vertex < mesh.materials.size() && mesh.materials[vertex] == material) {
                weight += 1.f - blend;
            }
            if (vertex < mesh.materials2.size() && mesh.materials2[vertex] == material) {
                weight += blend;
            }
            return weight;
        };

        TerrainScatterClearanceGrid clearanceGrid;
        clearanceGrid.cellSize = std::max(1.f, settings.maxClearance * 2.f);

        uint32_t totalInstances = 0;

        /// Хеш кандидата не зависит от индекса ячейки вдоль "вверх": у ячеек столбца одна точка по горизонтали.
        /// Иначе поверхность у границы ячеек по высоте на разных LOD садилась в соседние ячейки, и объект прыгал вбок
        const SR_MATH_NS::FVector3 absUp = mesh.up.Abs();
        uint32_t verticalAxis = 1;
        if (absUp.x > absUp.y && absUp.x > absUp.z) {
            verticalAxis = 0;
        }
        else if (absUp.z > absUp.y) {
            verticalAxis = 2;
        }

        const int32_t vertical = static_cast<int32_t>(verticalAxis);
        const int32_t axisU = vertical == 0 ? 1 : 0;
        const int32_t axisW = vertical == 2 ? 1 : 2;

        /// Кандидаты всех слоёв собираются за один проход по треугольникам - подготовка треугольника общая.
        /// Внутри слоя порядок треугольников прежний, поэтому ячейки (resolvedCells) достаются тем же треугольникам
        auto&& passes = gTerrainScatter.passes;
        if (passes.size() < settings.layers.size()) {
            passes.resize(settings.layers.size());
        }

        uint32_t passesCount = 0;
        for (uint32_t layerIndex = 0; layerIndex < settings.layers.size(); ++layerIndex) {
            auto&& layer = settings.layers[layerIndex];
            if (!layer.enabled || task.lod > layer.maxTerrainLod || layer.prototypes.empty() || layer.totalWeight <= 0.f || layer.density <= 0.f) {
                continue;
            }

            TerrainScatterLayerPass& pass = passes[passesCount++];
            pass.layerIndex = layerIndex;
            pass.spacing = layer.spacing;
            pass.invSpacing = 1.f / layer.spacing;
            pass.seed = TerrainScatterNoise::Hash(layer.seed * 0x632BE5ABU + layerIndex);
            pass.hasColumn = false;
            pass.resolvedCells.clear();
            pass.candidates.clear();
        }

        if (passesCount == 0) {
            result.bounds = SR_MATH_NS::AABB(mesh.origin, mesh.origin);
            return result;
        }

        for (uint64_t i = 0; i < indicesCount; i += 3) {
            const uint32_t i0 = mesh.indices[i];
            const uint32_t i1 = mesh.indices[i + 1];
            const uint32_t i2 = mesh.indices[i + 2];
            if (i0 >= mesh.positions.size() || i1 >= mesh.positions.size() || i2 >= mesh.positions.size()) SR_UNLIKELY_ATTRIBUTE {
                continue;
            }

            const SR_MATH_NS::FVector3 p0 = mesh.origin + mesh.positions[i0];
            const SR_MATH_NS::FVector3 p1 = mesh.origin + mesh.positions[i1];
            const SR_MATH_NS::FVector3 p2 = mesh.origin + mesh.positions[i2];

            const SR_MATH_NS::FVector3 e1 = p1 - p0;
            const SR_MATH_NS::FVector3 e2 = p2 - p0;

            if (mesh.maxEdgeLength > 0.f) {
                const float_t maxEdgeSq = mesh.maxEdgeLength * mesh.maxEdgeLength;
                if (e1.Dot(e1) > maxEdgeSq || e2.Dot(e2) > maxEdgeSq || (p2 - p1).Dot(p2 - p1) > maxEdgeSq) {
                    continue; /// мусорная вершина на стыке чанков
                }
            }

            const SR_MATH_NS::FVector3 cross = e1.Cross(e2);
            const float_t crossLength = cross.Length();
            if (crossLength < 1e-8f) {
                continue;
            }
            const SR_MATH_NS::FVector3 planeNormal = cross / crossLength;

            const float_t d00 = e1.Dot(e1);
            const float_t d01 = e1.Dot(e2);
            const float_t d11 = e2.Dot(e2);
            const float_t baryDenominator = d00 * d11 - d01 * d01;
            if (std::abs(baryDenominator) < 1e-12f) {
                continue;
            }

            const SR_MATH_NS::FVector3 triMin(std::min({ p0.x, p1.x, p2.x }), std::min({ p0.y, p1.y, p2.y }), std::min({ p0.z, p1.z, p2.z }));
            const SR_MATH_NS::FVector3 triMax(std::max({ p0.x, p1.x, p2.x }), std::max({ p0.y, p1.y, p2.y }), std::max({ p0.z, p1.z, p2.z }));

            for (uint32_t passIndex = 0; passIndex < passesCount; ++passIndex) {
                TerrainScatterLayerPass& pass = passes[passIndex];
                auto&& layer = settings.layers[pass.layerIndex];
                const float_t spacing = pass.spacing;
                const float_t invSpacing = pass.invSpacing;

                const int32_t minX = static_cast<int32_t>(std::floor(triMin.x * invSpacing));
                const int32_t minY = static_cast<int32_t>(std::floor(triMin.y * invSpacing));
                const int32_t minZ = static_cast<int32_t>(std::floor(triMin.z * invSpacing));
                const int32_t maxX = static_cast<int32_t>(std::floor(triMax.x * invSpacing));
                const int32_t maxY = static_cast<int32_t>(std::floor(triMax.y * invSpacing));
                const int32_t maxZ = static_cast<int32_t>(std::floor(triMax.z * invSpacing));

                /// Треугольник намного больше шага сетки - слой не для этого LOD
                if (static_cast<int64_t>(maxX - minX + 1) * (maxY - minY + 1) * (maxZ - minZ + 1) > 4096) {
                    continue;
                }

                const std::array<int32_t, 3> minCell = { minX, minY, minZ };
                const std::array<int32_t, 3> maxCell = { maxX, maxY, maxZ };

                /// Обход по столбцам ячеек вдоль verticalAxis: у кандидатов столбца общие хеши и горизонтальная точка,
                /// а точка посадки попадает в свою ячейку лишь у одной-двух ячеек столбца
                for (int32_t cu = minCell[axisU]; cu <= maxCell[axisU]; ++cu) {
                    for (int32_t cw = minCell[axisW]; cw <= maxCell[axisW]; ++cw) {
                        std::array<int32_t, 3> cell = { 0, 0, 0 };
                        cell[axisU] = cu;
                        cell[axisW] = cw;

                        /// Кандидат ячейки - случайная точка внутри неё, проецируется на треугольник вдоль "вверх"
                        if (!pass.hasColumn || pass.columnU != cu || pass.columnW != cw) {
                            const uint32_t h0 = TerrainScatterNoise::Hash(cell[0], cell[1], cell[2], pass.seed);
                            const uint32_t h1 = TerrainScatterNoise::Hash(h0 ^ 0x68E31DA4U);
                            const uint32_t h2 = TerrainScatterNoise::Hash(h1 ^ 0xB5297A4DU);

                            pass.columnHash = TerrainScatterNoise::Hash(h2 ^ 0x1B873593U);
                            pass.columnFraction = SR_MATH_NS::FVector3(
                                TerrainScatterNoise::ToFloat(h0),
                                TerrainScatterNoise::ToFloat(h1),
                                TerrainScatterNoise::ToFloat(h2)
                            );
                            pass.columnU = cu;
                            pass.columnW = cw;
                            pass.hasColumn = true;
                        }

                        const uint32_t h3 = pass.columnHash;
                        const SR_MATH_NS::FVector3 fraction = pass.columnFraction;

                        const auto candidateAt = [&](int32_t cv) {
                            SR_MATH_NS::FVector3 candidate;
                            for (int32_t axis = 0; axis < 3; ++axis) {
                                const int32_t index = axis == vertical ? cv : cell[axis];
                                candidate[axis] = (static_cast<float_t>(index) + fraction[axis]) * spacing;
                            }
                            return candidate;
                        };

                        int32_t firstV = minCell[vertical];
                        int32_t lastV = maxCell[vertical];
                        if (lastV > firstV) {
                            /// f(v) = hit_v / spacing - v почти линейна по индексу ячейки с наклоном -slope,
                            /// ячейка подходит при f(v) в [0, 1). Линейность нарушает только кривизна сферы - она в запасе
                            const SR_MATH_NS::FVector3 reference = candidateAt(firstV);
                            const SR_MATH_NS::FVector3 referenceUp = upAt(reference);
                            const float_t referenceDenominator = referenceUp.Dot(planeNormal);
                            if (std::abs(referenceDenominator) >= 0.1f) {
                                const float_t slope = referenceUp[vertical] * planeNormal[vertical] / referenceDenominator;
                                if (std::abs(slope) > 1e-3f) {
                                    const float_t t = (p0 - reference).Dot(planeNormal) / referenceDenominator;
                                    const float_t f = (reference[vertical] + referenceUp[vertical] * t) * invSpacing - static_cast<float_t>(firstV);

                                    float_t margin = 1.f;
                                    if (settings.isSphere) {
                                        const float_t columnLength = static_cast<float_t>(lastV - firstV + 1);
                                        const float_t radius = std::max(1.f, (p0 - settings.sphereCenter).Length());
                                        margin += columnLength * columnLength * spacing / radius;
                                    }

                                    const float_t bound0 = static_cast<float_t>(firstV) + (f - 1.f - margin) / slope;
                                    const float_t bound1 = static_cast<float_t>(firstV) + (f + margin) / slope;
                                    const float_t low = std::max(std::min(bound0, bound1), static_cast<float_t>(firstV));
                                    const float_t high = std::min(std::max(bound0, bound1), static_cast<float_t>(lastV));
                                    if (low > high) {
                                        continue;
                                    }
                                    lastV = static_cast<int32_t>(std::ceil(high));
                                    firstV = static_cast<int32_t>(std::floor(low));
                                }
                            }
                        }

                        for (int32_t cv = firstV; cv <= lastV; ++cv) {
                            cell[vertical] = cv;

                            const SR_MATH_NS::FVector3 candidate = candidateAt(cv);
                            const SR_MATH_NS::FVector3 candidateUp = upAt(candidate);
                            const float_t denominator = candidateUp.Dot(planeNormal);
                            if (std::abs(denominator) < 0.1f) {
                                continue; /// почти отвесный треугольник
                            }

                            const float_t t = (p0 - candidate).Dot(planeNormal) / denominator;
                            const SR_MATH_NS::FVector3 hit = candidate + candidateUp * t;

                            const SR_MATH_NS::FVector3 v = hit - p0;
                            const float_t d20 = v.Dot(e1);
                            const float_t d21 = v.Dot(e2);
                            const float_t b1 = (d11 * d20 - d01 * d21) / baryDenominator;
                            const float_t b2 = (d00 * d21 - d01 * d20) / baryDenominator;
                            const float_t b0 = 1.f - b1 - b2;
                            static constexpr float_t epsilon = -1e-5f;
                            if (b0 < epsilon || b1 < epsilon || b2 < epsilon) {
                                continue;
                            }

                            /// Объект принадлежит ячейке, только если точка посадки лежит в ней же:
                            /// иначе соседние по высоте ячейки дали бы второй объект в том же месте
                            if (static_cast<int32_t>(std::floor(hit.x * invSpacing)) != cell[0] ||
                                static_cast<int32_t>(std::floor(hit.y * invSpacing)) != cell[1] ||
                                static_cast<int32_t>(std::floor(hit.z * invSpacing)) != cell[2]
                            ) {
                                continue;
                            }

                            if (hasBounds && (
                                hit.x < boundsMin.x || hit.y < boundsMin.y || hit.z < boundsMin.z ||
                                hit.x >= boundsMax.x || hit.y >= boundsMax.y || hit.z >= boundsMax.z
                            )) {
                                continue;
                            }

                            /// Поиск после дешёвых проверок: ячейку пересекают десятки мелких треугольников,
                            /// но точка посадки попадает лишь в один
                            const uint64_t cellKey = TerrainScatterCellKey(cell[0], cell[1], cell[2]);
                            if (!pass.resolvedCells.emplace(cellKey).second) {
                                continue;
                            }

                            /// ---- правила
                            TerrainScatterPoint point;
                            point.position = hit;
                            point.up = upAt(hit);

                            SR_MATH_NS::FVector3 normal;
                            if (i0 < mesh.normals.size() && i1 < mesh.normals.size() && i2 < mesh.normals.size()) {
                                normal = mesh.normals[i0] * b0 + mesh.normals[i1] * b1 + mesh.normals[i2] * b2;
                            }
                            if (normal.Dot(normal) < 1e-8f) {
                                normal = planeNormal.Dot(point.up) < 0.f ? planeNormal * -1.f : planeNormal;
                            }
                            point.normal = normal.Normalized();
                            point.slope = point.normal.Dot(point.up);
                            point.height = settings.isSphere ? (hit - settings.sphereCenter).Length() : hit.y;

                            for (uint32_t material = 0; material < point.materialWeights.size(); ++material) {
                                point.materialWeights[material] = materialWeight(i0, material) * b0 + materialWeight(i1, material) * b1 + materialWeight(i2, material) * b2;
                            }

                            float_t probability = layer.density;
                            for (auto&& pRule : layer.rules) {
                                probability *= std::clamp(pRule->Evaluate(point), 0.f, 1.f);
                                if (probability <= 0.f) {
                                    break;
                                }
                            }

                            if (TerrainScatterNoise::ToFloat(h3) >= probability) {
                                continue;
                            }

                            pass.candidates.emplace_back(TerrainScatterCandidate {
                                .hit = hit,
                                .up = point.up,
                                .normal = point.normal,
                                .hash = h3,
                                .cellKey = cellKey
                            });
                        }
                    }
                }
            }
        }

        for (uint32_t passIndex = 0; passIndex < passesCount; ++passIndex) {
            TerrainScatterLayerPass& pass = passes[passIndex];
            auto&& layer = settings.layers[pass.layerIndex];
            const uint32_t layerIndex = pass.layerIndex;
            auto&& candidates = pass.candidates;

            /// Индекс группы прототипа в result.groups, создаётся по первому объекту
            SR_UTILS_NS::Vector<int32_t> groupIndices(layer.prototypes.size(), -1);

            /// Зазор и лимит жадные: побеждает обработанный раньше. Порядок треугольников у чанков разного LOD разный,
            /// поэтому кандидаты идут по хешу - из двух близких объектов на всех LOD остаётся один и тот же.
            /// Хеш общий у ячеек столбца (нависания, обрывы): при равных порядок задаёт ячейка, иначе он зависел бы
            /// от обхода треугольников и реализации std::sort
            std::sort(candidates.begin(), candidates.end(), [](const TerrainScatterCandidate& left, const TerrainScatterCandidate& right) {
                if (left.hash != right.hash) {
                    return left.hash < right.hash;
                }
                return left.cellKey < right.cellKey;
            });

            for (auto&& candidate : candidates) {
                if (settings.maxInstancesPerChunk > 0 && totalInstances >= settings.maxInstancesPerChunk) {
                    break;
                }

                if (layer.clearance > 0.f && !clearanceGrid.IsFree(candidate.hit, layer.clearance)) {
                    continue;
                }

                /// ---- прототип по весам
                const uint32_t h4 = TerrainScatterNoise::Hash(candidate.hash ^ 0xCC9E2D51U);
                float_t pick = TerrainScatterNoise::ToFloat(h4) * layer.totalWeight;
                uint32_t prototypeIndex = 0;
                for (; prototypeIndex + 1 < layer.prototypes.size(); ++prototypeIndex) {
                    pick -= layer.prototypes[prototypeIndex].weight;
                    if (pick < 0.f) {
                        break;
                    }
                }
                auto&& prototype = layer.prototypes[prototypeIndex];
                if (prototype.weight <= 0.f) {
                    continue;
                }

                /// ---- трансформ: ось Y объекта между "вверх" мира и нормалью, поворот вокруг неё
                SR_MATH_NS::FVector3 axisY = candidate.up * (1.f - layer.alignToNormal) + candidate.normal * layer.alignToNormal;
                axisY = axisY.Dot(axisY) > 1e-8f ? axisY.Normalized() : candidate.up;

                const SR_MATH_NS::FVector3 reference = std::abs(axisY.x) < 0.9f ? SR_MATH_NS::FVector3(1.f, 0.f, 0.f) : SR_MATH_NS::FVector3(0.f, 0.f, 1.f);
                const SR_MATH_NS::FVector3 tangent = axisY.Cross(reference).Normalized();
                const SR_MATH_NS::FVector3 bitangent = tangent.Cross(axisY);

                const uint32_t h5 = TerrainScatterNoise::Hash(h4 ^ 0xE6546B64U);
                const float_t yaw = layer.randomYaw ? TerrainScatterNoise::ToFloat(h5) * 6.28318530718f : 0.f;
                float_t yawSin = 0.f;
                float_t yawCos = 1.f;
                SR_MATH_NS::Deterministic::SinCos(yaw, yawSin, yawCos);
                const SR_MATH_NS::FVector3 axisX = tangent * yawCos + bitangent * yawSin;
                /// Z = X x Y: правая тройка, модель не зеркалится
                const SR_MATH_NS::FVector3 axisZ = axisX.Cross(axisY);

                const uint32_t h6 = TerrainScatterNoise::Hash(h5 ^ 0x85EBCA6BU);
                const float_t scale = (layer.scaleMin + (layer.scaleMax - layer.scaleMin) * TerrainScatterNoise::ToFloat(h6)) * prototype.scale;

                const SR_MATH_NS::FVector3 position = candidate.hit + axisY * (prototype.verticalOffset * scale - layer.embed);

                TerrainScatterInstanceGPU instance;
                instance.row0 = SR_MATH_NS::FVector4(axisX.x * scale, axisY.x * scale, axisZ.x * scale, position.x);
                instance.row1 = SR_MATH_NS::FVector4(axisX.y * scale, axisY.y * scale, axisZ.y * scale, position.y);
                instance.row2 = SR_MATH_NS::FVector4(axisX.z * scale, axisY.z * scale, axisZ.z * scale, position.z);

                int32_t& groupIndex = groupIndices[prototypeIndex];
                if (groupIndex < 0) {
                    groupIndex = static_cast<int32_t>(result.groups.size());
                    Group& group = result.groups.emplace_back();
                    group.layer = static_cast<uint16_t>(layerIndex);
                    group.prototype = static_cast<uint16_t>(prototypeIndex);
                }
                result.groups[groupIndex].instances.emplace_back(instance);
                if (layer.interactive) {
                    result.groups[groupIndex].ids.emplace_back(TerrainScatterHashCombine(layer.key, candidate.cellKey));
                }
                ++totalInstances;

                if (layer.clearance > 0.f) {
                    clearanceGrid.Add(candidate.hit, layer.clearance);
                }

                result.bounds.min = SR_MATH_NS::FVector3(std::min(result.bounds.min.x, position.x), std::min(result.bounds.min.y, position.y), std::min(result.bounds.min.z, position.z));
                result.bounds.max = SR_MATH_NS::FVector3(std::max(result.bounds.max.x, position.x), std::max(result.bounds.max.y, position.y), std::max(result.bounds.max.z, position.z));
            }
        }

        if (result.groups.empty()) {
            result.bounds = SR_MATH_NS::AABB(mesh.origin, mesh.origin);
        }

        return result;
    }

    uint64_t TerrainScatter::CalculateStructureHash() const {
        uint64_t hash = TerrainScatterHashCombine(0x5CA77E2ULL, m_layers.size());

        for (auto&& pLayer : m_layers) {
            if (!pLayer) {
                hash = TerrainScatterHashCombine(hash, 0);
                continue;
            }

            hash = TerrainScatterHashCombine(hash, pLayer->GetPrototypes().size());
            /// У групп слоя, доступного игре, есть id - смена флага требует перегенерации
            hash = TerrainScatterHashCombine(hash, pLayer->IsInteractive() ? 7 : 11);

            for (auto&& pPrototype : pLayer->GetPrototypes()) {
                if (!pPrototype) {
                    hash = TerrainScatterHashCombine(hash, 1);
                    continue;
                }

                hash = TerrainScatterHashCombine(hash, pPrototype->GetMesh().GetHash());

                for (auto&& part : pPrototype->GetParts()) {
                    hash = TerrainScatterHashCombine(hash, static_cast<uint64_t>(part.meshId));
                    hash = TerrainScatterHashCombine(hash, part.material.GetHash());
                }

                for (auto&& lod : pPrototype->GetLods()) {
                    uint32_t distanceBits = 0;
                    uint32_t ratioBits = 0;
                    std::memcpy(&distanceBits, &lod.maxDistance, sizeof(float_t));
                    std::memcpy(&ratioBits, &lod.simplifyRatio, sizeof(float_t));
                    hash = TerrainScatterHashCombine(hash, distanceBits);
                    hash = TerrainScatterHashCombine(hash, ratioBits);
                    hash = TerrainScatterHashCombine(hash, lod.castShadows ? 3 : 5);
                }
            }
        }

        return hash;
    }

    void TerrainScatter::DestroySlots() {
        if (m_root && !m_root->IsDestroyed()) {
            m_root->Destroy();
        }
        m_root = nullptr;
        m_slots.clear();
        m_layerSlotOffsets.clear();
    }

    void TerrainScatter::BuildSlots(Terrain& terrain) {
        SR_TRACY_ZONE;

        DestroySlots();

        /// Объекты рендереров живут под пулом чанков: его дочерние объекты не сохраняются со сценой,
        /// а локальные координаты в нём - координаты террейна (сдвиг мира FloatingOrigin переносит их вместе с чанками)
        auto&& pChunkGenerator = terrain.GetChunkGenerator();
        auto&& pPool = pChunkGenerator ? pChunkGenerator->GetPoolObject().DynamicCast<SR_UTILS_NS::GameObject>() : SR_UTILS_NS::GameObject::Ptr();
        if (!pPool) {
            SR_WARN("TerrainScatter::BuildSlots() : terrain chunk generator has no pool object! Scatter is not rendered.");
            return;
        }

        pPool->SetChildrenTransient(true);
        m_root = pPool->CreateChild("Terrain Scatter");
        if (!m_root) {
            return;
        }
        m_root->SetChildrenTransient(true);

        for (uint32_t layerIndex = 0; layerIndex < m_layers.size(); ++layerIndex) {
            m_layerSlotOffsets.emplace_back(static_cast<uint32_t>(m_slots.size()));

            auto&& pLayer = m_layers[layerIndex];
            if (!pLayer) {
                continue;
            }

            for (auto&& pPrototype : pLayer->GetPrototypes()) {
                PrototypeSlot& slot = m_slots.emplace_back();
                if (!pPrototype || pPrototype->GetMesh().empty()) {
                    continue;
                }

                float_t previousDistance = 0.f;
                for (auto&& lod : pPrototype->GetLods()) {
                    /// Уровни идут по возрастанию дистанции; неупорядоченный уровень не рисуется
                    const float_t distance = std::max(previousDistance, lod.maxDistance);
                    previousDistance = distance;

                    slot.lodDistances.emplace_back(distance);
                    slot.lists.emplace_back();
                    auto&& renderers = slot.renderers.emplace_back();

                    for (auto&& part : pPrototype->GetParts()) {
                        auto&& pObject = m_root->CreateChild(SR_FORMAT("{} LOD{} #{}", pPrototype->GetMesh().GetBaseNameView(), slot.lodDistances.size() - 1, part.meshId));
                        if (!pObject) {
                            continue;
                        }

                        auto&& pRenderer = pObject->AddComponent<TerrainScatterRenderer>();
                        if (!pRenderer) {
                            SR_ERROR("TerrainScatter::BuildSlots() : failed to add scatter renderer!");
                            continue;
                        }

                        if (!part.material.empty()) {
                            pRenderer->SetMaterial(part.material);
                        }
                        pRenderer->SetGeometry(pPrototype->GetMesh(), part.meshId, lod.simplifyRatio);
                        pRenderer->SetCastShadows(lod.castShadows);
                        pRenderer->SetUseColorBuffer(false);

                        renderers.emplace_back(pRenderer);
                    }
                }

                slot.maxDistance = previousDistance;
            }
        }
    }

    void TerrainScatter::ApplyResults() {
        SR_TRACY_ZONE;

        static SR_THREAD_LOCAL SR_UTILS_NS::Vector<Result> results;
        {
            std::lock_guard lock(m_queueMutex);
            results.swap(m_results);
        }

        for (auto&& result : results) {
            auto&& pIt = m_entries.find(result.pChunk);
            if (pIt == m_entries.end() || pIt->second.generation != result.generation) {
                continue; /// чанк перегенерирован или выгружен
            }

            pIt->second.groups = std::move(result.groups);
            pIt->second.bounds = result.bounds;
            pIt->second.hasResult = true;
            MarkInstancesChanged();
        }

        results.clear();
    }

    void TerrainScatter::UpdateVisibility() {
        SR_TRACY_ZONE;

        /// Новый чанк, ждущий замены (IsHidden), загружается с выключенным объектом - его объекты показывать рано
        for (auto&& [pChunk, entry] : m_entries) {
            auto&& pObject = pChunk->GetObject();
            const bool isVisible = pObject && pObject->IsEnabled() && !entry.isSuppressed;
            if (entry.isVisible != isVisible) {
                entry.isVisible = isVisible;
                MarkInstancesChanged();
            }
        }
    }

    void TerrainScatter::RebuildVisible(const Terrain& terrain) {
        SR_TRACY_ZONE;

        const auto observer = terrain.GetObserver();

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

        for (auto&& slot : m_slots) {
            for (auto&& list : slot.lists) {
                list.clear();
            }
        }

        uint32_t total = 0;
        uint32_t drawn = 0;

        const auto addVisible = [&observer](PrototypeSlot& slot, const TerrainScatterInstanceGPU& instance) -> bool {
            const SR_MATH_NS::FVector3 delta = instance.GetPosition() - observer.position;
            const float_t distanceSq = delta.Dot(delta);
            if (distanceSq >= slot.maxDistance * slot.maxDistance) {
                return false;
            }

            uint32_t lod = 0;
            while (lod + 1 < slot.lodDistances.size() && distanceSq >= slot.lodDistances[lod] * slot.lodDistances[lod]) {
                ++lod;
            }

            slot.lists[lod].emplace_back(instance);
            return true;
        };

        const bool hasOverrides = !m_overrides.empty();
        static SR_THREAD_LOCAL SR_UTILS_NS::Vector<uint32_t> overlapping;

        for (auto&& [pChunk, entry] : m_entries) {
            for (auto&& group : entry.groups) {
                total += static_cast<uint32_t>(group.instances.size());
            }

            if (!entry.isVisible || entry.groups.empty()) {
                continue;
            }

            const SR_MATH_NS::FVector3 closest(
                std::clamp(observer.position.x, entry.bounds.min.x, entry.bounds.max.x),
                std::clamp(observer.position.y, entry.bounds.min.y, entry.bounds.max.y),
                std::clamp(observer.position.z, entry.bounds.min.z, entry.bounds.max.z)
            );
            const float_t boundsDistance = (observer.position - closest).Length();

            /// Конус с запасом проверяется по чанку целиком: тени от объектов чуть за кадром не пропадают
            if (canCull && !cone.IsVisible(entry.bounds)) {
                continue;
            }

            if (hasOverrides) {
                CollectOverlappingOverrides(entry.bounds, overlapping);
            }

            for (auto&& group : entry.groups) {
                if (group.layer >= m_layerSlotOffsets.size()) SR_UNLIKELY_ATTRIBUTE {
                    continue;
                }

                const uint32_t slotIndex = m_layerSlotOffsets[group.layer] + group.prototype;
                if (slotIndex >= m_slots.size()) SR_UNLIKELY_ATTRIBUTE {
                    continue;
                }

                auto&& slot = m_slots[slotIndex];
                if (slot.lodDistances.empty() || boundsDistance > slot.maxDistance) {
                    continue;
                }

                const bool isOverridable = hasOverrides && group.ids.size() == group.instances.size();

                for (SR_UTILS_NS::SizeType i = 0; i < group.instances.size(); ++i) {
                    if (isOverridable && IsOverridden(group.instances[i].GetPosition(), group.ids[i], overlapping)) {
                        continue;
                    }

                    if (addVisible(slot, group.instances[i])) {
                        ++drawn;
                    }
                }
            }
        }

        for (auto&& override : m_overrides) {
            total += static_cast<uint32_t>(override.instances.size());

            for (auto&& instance : override.instances) {
                if (instance.layer < 0 || static_cast<uint32_t>(instance.layer) >= m_layerSlotOffsets.size() || instance.prototype < 0) {
                    continue;
                }

                const uint32_t layerIndex = static_cast<uint32_t>(instance.layer);
                const uint32_t layerEnd = layerIndex + 1 < m_layerSlotOffsets.size() ? m_layerSlotOffsets[layerIndex + 1] : static_cast<uint32_t>(m_slots.size());
                const uint32_t slotIndex = m_layerSlotOffsets[layerIndex] + static_cast<uint32_t>(instance.prototype);
                if (slotIndex >= layerEnd || m_slots[slotIndex].lodDistances.empty()) {
                    continue;
                }

                if (canCull && !cone.IsVisible(SR_MATH_NS::AABB(instance.position, instance.position))) {
                    continue;
                }

                if (addVisible(m_slots[slotIndex], TerrainScatterToGPU(instance))) {
                    ++drawn;
                }
            }
        }

        for (auto&& slot : m_slots) {
            for (uint32_t lod = 0; lod < slot.renderers.size(); ++lod) {
                for (auto&& pRenderer : slot.renderers[lod]) {
                    pRenderer->SetInstances(slot.lists[lod]);
                }
            }
        }

        m_totalInstances = total;
        m_drawnInstances = drawn;
        m_lastObserverPosition = observer.position;
        m_lastObserverDirection = observer.direction.Length() > 0.5f ? observer.direction.Normalized() : SR_MATH_NS::FVector3();
        m_isVisibleDirty = false;
    }

    void TerrainScatter::Update(Terrain& terrain, float_t dt) {
        SR_TRACY_ZONE;

        m_pFrameSettings = nullptr;

        if (!m_enabled) {
            if (m_root || !m_entries.empty()) {
                Shutdown();
            }
            return;
        }

        /// Набор слоёв/прототипов/LOD/частей изменился - рендереры пересоздаются, старые объекты чанков
        /// ссылаются на прежние индексы и выводятся заново
        const uint64_t structureHash = CalculateStructureHash();
        if (structureHash != m_structureHash) {
            const bool hadStructure = m_structureHash != 0;
            m_structureHash = structureHash;
            BuildSlots(terrain);
            MarkInstancesChanged();
            if (hadStructure && !m_entries.empty()) {
                /// Группы ссылаются на индексы прежних прототипов
                for (auto&& [pChunk, entry] : m_entries) {
                    entry.groups.clear();
                }
                m_isRegenerateRequested = true;
            }
        }

        if (m_isRegenerateRequested) {
            m_isRegenerateRequested = false;
            /// Старые объекты остаются, пока заменяемые чанки не уйдут
            if (auto&& pChunkGenerator = terrain.GetChunkGenerator()) {
                /// Перегенерация через замену чанков: каждый новый чанк заново пришлёт свою поверхность
                pChunkGenerator->InvalidateRegion(SR_MATH_NS::AABB(SR_MATH_NS::FVector3(-1e9f), SR_MATH_NS::FVector3(1e9f)));
            }
            MarkInstancesChanged();
        }

        ApplyResults();
        UpdateVisibility();

        for (auto&& slot : m_slots) {
            for (auto&& renderers : slot.renderers) {
                for (auto&& pRenderer : renderers) {
                    pRenderer->FreeRetired();
                }
            }
        }

        const auto observer = terrain.GetObserver();
        const bool moved = (observer.position - m_lastObserverPosition).Length() > std::max(0.1f, m_rebuildDistance);

        {
            std::lock_guard lock(m_queueMutex);
            m_queueObserver = observer.position;
        }

        bool rotated = false;
        if (m_frustumCulling && observer.fovY > 0.f && observer.direction.Length() > 0.5f) {
            const float_t cosAngle = std::clamp(observer.direction.Normalized().Dot(m_lastObserverDirection), -1.f, 1.f);
            rotated = std::acos(cosAngle) > SR_RAD(std::max(1.f, m_cullMarginDegrees)) * 0.5f;
        }

        if (moved || rotated || m_isVisibleDirty) {
            RebuildVisible(terrain);
        }
    }
}

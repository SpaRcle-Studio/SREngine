//
// Created by Monika on 27.09.2026.
//

#ifndef SR_ENGINE_WORLD_TERRAIN_GRASS_H
#define SR_ENGINE_WORLD_TERRAIN_GRASS_H

#include <Engine/World/TerrainGrassRenderer.h>

#include <Utils/FileSystem/Path.h>
#include <Utils/Math/AABB.h>
#include <Utils/Types/FlatHashMap.h>
#include <Utils/Types/Thread.h>
#include <Utils/Types/RefObject.h>

namespace SR_CORE_NS {
    class Terrain;
    class ITerrainChunk;
    struct TerrainGrassThreadLocal;

    /// Входные данные для генерации травы чанка. Позиции и нормали - в мировых осях относительно
    /// позиции объекта чанка (т.е. уже с учётом масштаба чанка, но без переноса).
    struct TerrainGrassSourceMesh {
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> positions;
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> normals;
        SR_UTILS_NS::Vector<uint32_t> materials;  /// опционально, по вершине: основной материал
        SR_UTILS_NS::Vector<uint32_t> materials2; /// опционально, по вершине: второй материал
        SR_UTILS_NS::Vector<float_t> blends;      /// опционально, по вершине: доля второго материала [0, 1]
        SR_UTILS_NS::Vector<uint32_t> indices;
        SR_MATH_NS::FVector3 origin;     /// мировая позиция объекта чанка (для детерминированного шума)
        /// Направление "вверх" поверхности чанка: от него считаются наклон и плоскость ячеек/шума
        SR_MATH_NS::FVector3 up = SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
        /// Треугольники marching cubes лежат внутри одного вокселя, поэтому ребро длиннее этого значения
        /// означает мусорную вершину (на стыках чанков). Такие треугольники пропускаются. 0 - без проверки.
        float_t maxEdgeLength = 0.f;
        /// Травинки вне этих границ (в тех же осях, что и positions) отбрасываются. Пустые границы - без проверки.
        SR_MATH_NS::AABB bounds = SR_MATH_NS::AABB(SR_MATH_NS::FVector3(0.f), SR_MATH_NS::FVector3(0.f));
        /// LOD чанка-источника: у дальних чанков (LOD > 0) трава прореживается по дистанции уже при генерации
        uint8_t terrainLod = 0;
    };

    /// Меш поверхности чанка, общий для травы и объектов на поверхности. Его читают их фоновые потоки,
    /// поэтому после передачи не меняется. Копии указателя делает только поток сцены
    class TerrainGrassSourceMeshData final : public SR_HTYPES_NS::RefObject<TerrainGrassSourceMeshData> {
        using Super = SR_HTYPES_NS::RefObject<TerrainGrassSourceMeshData>;
    public:
        TerrainGrassSourceMeshData() { }

        TerrainGrassSourceMesh data;
    };

    /// Опциональная система травы террейна.
    /// Генерация: травинки рассыпаются прямо по треугольникам marching cubes меша (работает на склонах,
    /// нависаниях и в пещерах), число травинок на треугольник = площадь * плотность * маска.
    /// Маска = плавный фильтр по наклону * многослойный шум (поляны/проплешины) * фильтр по материалу.
    /// Кандидаты стоят по мировой сетке и проецируются на треугольники, поэтому положение травинки не зависит от чанка и его LOD.
    /// Генерация идёт в фоновом потоке, рендер - см. TerrainGrassRenderer.

    /// @noCopyable @noMovable
    class TerrainGrass : public SR_HTYPES_NS::RefObject<TerrainGrass>, public SR_UTILS_NS::Serializable {
        friend TerrainGrassThreadLocal;
        using Super = SR_HTYPES_NS::RefObject<TerrainGrass>;
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<TerrainGrass>;

    public:
        TerrainGrass();
        ~TerrainGrass() override;

    public:
        SR_NODISCARD bool IsEnabled() const noexcept { return m_enabled; }
        /// Трава растёт на чанках с LOD не выше этого
        SR_NODISCARD uint32_t GetMaxTerrainLod() const noexcept { return m_maxTerrainLod; }

        /// Поток сцены. Генерация пойдёт в фоне. Пустой меш (или nullptr) - травы у чанка нет
        void OnChunkGenerated(Terrain& terrain, ITerrainChunk& chunk, const SR_HTYPES_NS::Ref<TerrainGrassSourceMeshData>& pMesh);
        void OnChunkDeactivated(ITerrainChunk& chunk);
        /// Первичная генерация травы чанка завершена (результат применён) или травы у чанка нет
        SR_NODISCARD bool IsChunkReady(const ITerrainChunk& chunk) const;

        void Update(Terrain& terrain, float_t dt);
        /// Следы приминания хранятся в мировых координатах и переезжают вместе с миром
        void OnOriginShifted(const SR_MATH_NS::FVector3& delta);
        /// Останавливает фоновый поток и снимает траву со всех чанков.
        void Shutdown();

        SR_NODISCARD TerrainGrassLodParams GetLodParams() const;

    private:
        /// Исходный меш чанка, общий для задачи генерации и для последующих перегенераций
        using SourceMeshPtr = SR_HTYPES_NS::Ref<TerrainGrassSourceMeshData>;

        struct Task {
            uint64_t generation = 0;
            SR_HTYPES_NS::Ref<TerrainGrassRenderer> pRenderer;
            SourceMeshPtr pMesh;
            /// Позиция наблюдателя, от которой отбираются травинки по LOD (дальние не генерируются)
            SR_MATH_NS::FVector3 observer;
            /// Первая генерация чанка: от неё зависит смена LOD (заменяемый чанк ждёт траву замены), поэтому вне очереди
            bool isInitial = false;
            /// Границы чанка в координатах террейна: ближние к текущему наблюдателю генерируются раньше
            SR_MATH_NS::FVector3 boundsMin;
            SR_MATH_NS::FVector3 boundsMax;
            /// Расстояние до чанка от наблюдателя, по которому сгенерирована показанная сейчас трава
            float_t appliedDistance = 0.f;
        };

        struct Source {
            SourceMeshPtr pMesh;
            SR_MATH_NS::FVector3 observer; /// позиция наблюдателя при последней генерации
            /// Задача уже в очереди или в работе. Новая не ставится, иначе при движении результат постоянно
            /// устаревает (поколение растёт) и чанк так и не получает траву
            bool isPending = false;
            /// Результат хотя бы одной генерации уже применён к рендереру
            bool isApplied = false;
            /// Последний результат обрезан maxInstancesPerChunk по дистанции - он зависит от точки генерации целиком
            bool isTruncated = false;
        };

        struct Result {
            uint64_t generation = 0;
            SR_HTYPES_NS::Ref<TerrainGrassRenderer> pRenderer;
            SR_UTILS_NS::Vector<TerrainGrassInstance> instances;
            SR_UTILS_NS::Vector<TerrainGrassCell> cells;
            bool isTruncated = false;
        };

        struct Settings {
            float_t density = 0.f;
            float_t cellSize = 0.f;
            float_t slopeMin = 0.f;
            float_t slopeMax = 0.f;
            float_t noiseScale = 0.f;
            float_t noiseThreshold = 0.f;
            float_t noiseContrast = 0.f;
            float_t detailNoiseScale = 0.f;
            uint32_t maxInstancesPerChunk = 0;
            int64_t seed = 0;
            SR_UTILS_NS::Vector<uint32_t> allowedMaterials;
            bool materialWeightDensity = true;
            float_t materialWeightThreshold = 0.f;
            TerrainGrassLodParams lod;
            float_t generationMargin = 0.f;
            float_t clumpSize = 0.f;
            float_t dryNoiseScale = 0.f;
            float_t colorNoiseScale = 0.f;
        };

        void StartWorker();
        void StopWorker();
        /// Тело потока движка: одна задача за вызов. false - поток завершается.
        /// Без SR_THREADS_ALLOWED (веб) вызывается из главного цикла через Thread::Factory::ManuallyUpdateThreads
        bool WorkerStep();

        SR_NODISCARD Settings MakeSettings() const;
        SR_NODISCARD static Result Generate(const Settings& settings, Task&& task);

        /// Приминатели и следы - в мировых координатах, наблюдатель травы - в координатах террейна
        void UpdateBenders(float_t dt, const SR_MATH_NS::FVector3& terrainOrigin);
        void QueueGeneration(const SR_HTYPES_NS::Ref<TerrainGrassRenderer>& pRenderer, Source& source, const SR_MATH_NS::FVector3& appliedObserver);
        SR_NODISCARD static float_t DistanceToBounds(const SR_MATH_NS::FVector3& point, const SR_MATH_NS::FVector3& boundsMin, const SR_MATH_NS::FVector3& boundsMax);
        SR_NODISCARD static float_t FarthestDistanceToBounds(const SR_MATH_NS::FVector3& point, const SR_MATH_NS::FVector3& boundsMin, const SR_MATH_NS::FVector3& boundsMax);
        /// Верхняя оценка max по точкам p области (|p - from| - |p - to|): насколько наблюдатель, перейдя из from в to,
        /// мог приблизиться к какой-либо точке области
        SR_NODISCARD static float_t MaxApproachToBounds(const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const SR_MATH_NS::FVector3& boundsMin, const SR_MATH_NS::FVector3& boundsMax);
        /// Перегенерация изменит видимую траву чанка. Для неизменного результата переносит точку генерации в observer
        SR_NODISCARD static bool IsRegenerationNeeded(Source& source, const SR_MATH_NS::FVector3& observer, float_t threshold, float_t instanceMaxDistance);
        void UpdateRegeneration(const SR_MATH_NS::FVector3& observer);

        SR_NODISCARD SR_HTYPES_NS::Ref<TerrainGrassRenderer> GetOrCreateRenderer(ITerrainChunk& chunk);
        /// Рендерер из пула объектов мог остаться с режимом и материалом прошлой настройки
        void ApplyRenderMode(TerrainGrassRenderer& renderer, bool force) const;
        /// Смена режима меняет плотность и материал - траву всех чанков нужно сгенерировать заново
        void UpdateRenderMode();
        SR_NODISCARD uint64_t NextGeneration(TerrainGrassRenderer* pRenderer);

    private:
        /// @property
        bool m_enabled = true;
        /// @property @tooltip(Blades - каждая травинка геометрией. Cards - пучки из текстурированных квадов: в разы меньше инстансов и вершин. Смена перегенерирует траву)
        TerrainGrassRenderMode m_renderMode = TerrainGrassRenderMode::Blades;
        /// @property
        /// @customArgs(pick: enabled, filter name: Material, relative: resources)
        /// @customArg(filter value: mat)
        SR_UTILS_NS::Path m_material = "Engine/Materials/terrain-grass.mat";
        /// @property
        /// @customArgs(pick: enabled, filter name: Material, relative: resources)
        /// @customArg(filter value: mat)
        SR_UTILS_NS::Path m_cardsMaterial = "Engine/Materials/terrain-grass-cards.mat";

        /// @property @group(Placement) @tooltip(Режим Blades: травинок на квадратный метр горизонтальной поверхности)
        float_t m_density = 60.f;
        /// @property @group(Placement) @tooltip(Режим Cards: пучков на квадратный метр горизонтальной поверхности)
        float_t m_cardsDensity = 4.f;
        /// @property @group(Placement) @tooltip(Размер ячейки LOD/отсечения в метрах)
        float_t m_cellSize = 8.f;
        /// @property @group(Placement) @tooltip(Ниже этого значения dot(normal, up) травы нет)
        float_t m_slopeMin = 0.55f;
        /// @property @group(Placement) @tooltip(Выше этого значения dot(normal, up) полная плотность)
        float_t m_slopeMax = 0.8f;
        /// @property @group(Placement)
        float_t m_noiseScale = 0.02f;
        /// @property @group(Placement) @tooltip(Порог шума: чем выше, тем больше проплешин)
        float_t m_noiseThreshold = 0.3f;
        /// @property @group(Placement)
        float_t m_noiseContrast = 3.f;
        /// @property @group(Placement)
        float_t m_detailNoiseScale = 0.15f;
        /// @property @group(Placement)
        uint32_t m_maxInstancesPerChunk = 2000000;
        /// @property @group(Placement) @tooltip(Запас дистанции в метрах: травинки генерируются с плотностью LOD на (дистанция - запас). Больше - реже перегенерация, больше памяти)
        float_t m_generationMargin = 24.f;
        /// @property @group(Placement) @tooltip(Перегенерировать траву чанка, когда наблюдатель относительно точки генерации мог приблизиться к какой-либо части чанка на это расстояние (метры). Должно быть меньше generationMargin)
        float_t m_regenerateDistance = 16.f;
        /// @property @group(Placement)
        int64_t m_seed = 1337;
        /// @property @group(Placement) @tooltip(Пустой список - трава на любом материале)
        SR_UTILS_NS::Vector<uint32_t> m_allowedMaterials = { 0 };
        /// @property @group(Placement) @tooltip(Плотность травы пропорциональна доле разрешённых материалов в точке (с учётом смешивания))
        bool m_materialWeightDensity = true;
        /// @property @group(Placement) @tooltip(Если доля разрешённых материалов меньше этого значения - травы нет)
        float_t m_materialWeightThreshold = 0.1f;

        /// @property @group(Variation) @tooltip(Размер кланпа в метрах: травинки кланпа получают общую высоту и оттенок. Применяется при перегенерации)
        float_t m_clumpSize = 1.1f;
        /// @property @group(Variation) @tooltip(Масштаб шума пятен сухой травы. Применяется при перегенерации)
        float_t m_dryNoiseScale = 0.02f;
        /// @property @group(Variation) @tooltip(Масштаб шума оттенка травы. Применяется при перегенерации)
        float_t m_colorNoiseScale = 0.08f;

        /// @property @group(LOD) @tooltip(Трава растёт на чанках террейна с LOD не выше этого. Чанк LOD0 виден примерно до chunkSize * 2 * splitDistance, поэтому для дальней травы нужны LOD 1-2; их трава прореживается по дистанции уже при генерации)
        uint32_t m_maxTerrainLod = 0;
        /// @property @group(LOD)
        float_t m_fullDensityDistance = 12.f;
        /// @property @group(LOD)
        float_t m_maxDistance = 140.f;
        /// @property @group(LOD)
        float_t m_falloff = 1.6f;
        /// @property @group(LOD)
        float_t m_minKeep = 0.04f;
        /// @property @group(LOD) @drag(0.01f) @range(0.f, 1.f)
        /// @tooltip(Доля рисуемых травинок (по rank, как LOD по дистанции). Меняется без перегенерации: генерируется полная плотность)
        float_t m_densityScale = 1.f;
        /// @property @group(LOD) @tooltip(Ячейки дальше этой дистанции рисуются травинками из lowSegments сегментов. 0 - всегда segments)
        float_t m_segmentsLodDistance = 25.f;
        /// @property @group(LOD) @tooltip(Ячейки дальше этой дистанции рисуются травинками из farSegments сегментов. 0 - без дальней ступени)
        float_t m_farSegmentsLodDistance = 60.f;
        /// @property @group(LOD) @range(1, 7)
        uint32_t m_segments = 5;
        /// @property @group(LOD) @range(1, 7)
        uint32_t m_lowSegments = 2;
        /// @property @group(LOD) @range(1, 7)
        uint32_t m_farSegments = 1;
        /// @property @group(LOD) @range(1, 4) @tooltip(Режим Cards: квадов в ближнем пучке)
        uint32_t m_cardQuads = 3;
        /// @property @group(LOD) @range(1, 4) @tooltip(Режим Cards: квадов в пучке дальше segmentsLodDistance)
        uint32_t m_lowCardQuads = 2;
        /// @property @group(LOD) @range(1, 4) @tooltip(Режим Cards: квадов в пучке дальше farSegmentsLodDistance. Одиночный квад разворачивается к камере)
        uint32_t m_farCardQuads = 1;
        /// @property @group(LOD) @tooltip(Режим Cards: квады пучка изогнуты дугой и наклонены веером - сверху пучок выглядит объёмным, а не крестом. Вдвое больше треугольников. Форма - cardCurl/cardLean/cardSplay материала)
        bool m_curvedCards = false;

        /// @property @group(Render) @tooltip(Работает только если каскады теней рисуются без инстансинга)
        bool m_castShadows = false;
        /// @property @group(Render) @tooltip(Отсекать ячейки по фрустуму камеры. Пересобирает командные буферы при повороте камеры)
        bool m_frustumCulling = true;
        /// @property @group(Render) @tooltip(Запас угла отсечения в градусах. Больше - реже пересборка командных буферов при повороте камеры)
        float_t m_cullMarginDegrees = 20.f;

        /// @property @group(Bending) @tooltip(Шаг между точками следа в метрах)
        float_t m_trailSpacing = 0.3f;
        /// @property @group(Bending) @tooltip(Максимальная дистанция от камеры, на которой учитываются приминающие объекты)
        float_t m_bendMaxDistance = 40.f;

        /// @property @group(Stats) @readOnly @dontSave
        uint32_t m_totalInstances = 0;
        /// @property @group(Stats) @readOnly @dontSave
        uint32_t m_drawnInstances = 0;

    private:
        SR_UTILS_NS::Vector<SR_HTYPES_NS::Ref<TerrainGrassRenderer>> m_renderers;
        /// Отключённые рендереры, у которых ещё живы старые буферы инстансов (ждут смены кадров свапчейна)
        SR_UTILS_NS::Vector<SR_HTYPES_NS::Ref<TerrainGrassRenderer>> m_retiredRenderers;
        SR_HTYPES_NS::FlatHashMap<TerrainGrassRenderer*, uint64_t> m_generations;
        /// Исходный меш чанка - для перегенерации при смещении наблюдателя
        SR_HTYPES_NS::FlatHashMap<TerrainGrassRenderer*, Source> m_sources;
        uint64_t m_generationCounter = 0;

        std::mutex m_queueMutex;
        SR_UTILS_NS::Vector<Task> m_tasks;
        /// Наблюдатель на последнем кадре (под m_queueMutex): при быстром полёте расстояние на момент постановки устаревает
        SR_MATH_NS::FVector3 m_queueObserver;
        SR_UTILS_NS::Vector<Result> m_results;
        SR_HTYPES_NS::Thread::Ptr m_worker = nullptr;
        std::atomic<bool> m_stopWorker = false;

        SR_MATH_NS::FVector3 m_lastObserverPosition = SR_MATH_NS::FVector3(SR_FLOAT_MAX);
        SR_MATH_NS::FVector3 m_lastObserverDirection;
        TerrainGrassLodParams m_lastLodParams;
        bool m_lastCanCull = false;
        bool m_forceLodUpdate = true;
        TerrainGrassRenderMode m_appliedRenderMode = TerrainGrassRenderMode::Blades;

        struct TrailPoint {
            SR_MATH_NS::FVector3 position;
            SR_MATH_NS::FVector3 direction;
            float_t radius = 0.f;
            float_t strength = 0.f;
            float_t age = 0.f;
        };

        /// След одного объекта - полилиния от старых точек к новым. Живёт и после отключения объекта, пока не угаснет.
        struct Trail {
            SR_UTILS_NS::Vector<TrailPoint> points;
            float_t duration = 1.f;
            float_t maxLength = 0.f;
            bool isOwnerAlive = false;
        };

        SR_HTYPES_NS::FlatHashMap<const void*, Trail> m_trails;
        TerrainGrassBenders::Ptr m_pBenders;
        SR_UTILS_NS::Vector<TerrainGrassBenderGPU> m_benderData;
        uint32_t m_lastBendersCount = 0;

    };
}

#endif //SR_ENGINE_WORLD_TERRAIN_GRASS_H

//
// Created by Monika on 28.11.2026.
//

#ifndef SR_ENGINE_WORLD_TERRAIN_SCATTER_H
#define SR_ENGINE_WORLD_TERRAIN_SCATTER_H

#include <Engine/World/TerrainGrass.h>
#include <Engine/World/TerrainScatterRules.h>
#include <Engine/World/TerrainScatterRenderer.h>

#include <Utils/ECS/GameObject.h>

namespace SR_CORE_NS {
    class Terrain;
    class ITerrainChunk;

    /// Часть модели: меш файла (meshId) со своим материалом. Например, кора и листва дерева
    struct TerrainScatterMeshPart : public SR_UTILS_NS::Serializable {
        SR_STRUCT()
    public:
        /// @property @tooltip(Номер меша в файле модели (по порядку материалов))
        int32_t meshId = 0;
        /// @property
        /// @customArgs(pick: enabled, filter name: Material, relative: resources)
        /// @customArg(filter value: mat)
        SR_UTILS_NS::Path material;
    };

    /// Уровень детализации прототипа. Уровни идут по возрастанию maxDistance
    struct TerrainScatterLod : public SR_UTILS_NS::Serializable {
        SR_STRUCT()
    public:
        /// @property @tooltip(Уровень рисуется до этой дистанции от наблюдателя (метры))
        float_t maxDistance = 100.f;
        /// @property @tooltip(Доля треугольников исходного меша (meshoptimizer). 1 - без упрощения)
        float_t simplifyRatio = 1.f;
        /// @property
        bool castShadows = true;
    };

    /// Объект слоя, доступного игре (TerrainScatterLayer::interactive), в координатах террейна
    struct TerrainScatterInstance : public SR_UTILS_NS::Serializable {
        SR_STRUCT()
    public:
        /// @property @tooltip(Слой и ячейка сетки кандидатов, где стоит объект. Уникален в слое, не зависит от LOD чанка)
        uint64_t id = 0;
        /// @property
        int32_t layer = 0;
        /// @property
        int32_t prototype = 0;
        /// @property
        SR_MATH_NS::FVector3 position;
        /// @property @tooltip(Оси модели с масштабом; Y - "вверх" модели)
        SR_MATH_NS::FVector3 axisX;
        /// @property
        SR_MATH_NS::FVector3 axisY;
        /// @property
        SR_MATH_NS::FVector3 axisZ;
    };

    /// Вариант объекта слоя: модель, её части и LOD
    /// @noCopyable
    class TerrainScatterPrototype : public SR_UTILS_NS::Serializable, public SR_HTYPES_NS::RefObject<TerrainScatterPrototype> {
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<TerrainScatterPrototype>;

    public:
        TerrainScatterPrototype();

    public:
        SR_NODISCARD SR_UTILS_NS::StringAtom GetName() const noexcept { return m_name; }
        SR_NODISCARD const SR_UTILS_NS::Path& GetMesh() const noexcept { return m_mesh; }
        SR_NODISCARD const SR_UTILS_NS::Vector<TerrainScatterMeshPart>& GetParts() const noexcept { return m_parts; }
        SR_NODISCARD const SR_UTILS_NS::Vector<TerrainScatterLod>& GetLods() const noexcept { return m_lods; }
        SR_NODISCARD float_t GetWeight() const noexcept { return m_weight; }
        SR_NODISCARD float_t GetScale() const noexcept { return m_scale; }
        SR_NODISCARD float_t GetVerticalOffset() const noexcept { return m_verticalOffset; }
        /// Дальность самого дальнего LOD
        SR_NODISCARD float_t GetMaxDistance() const noexcept;

    private:
        /// @property
        SR_UTILS_NS::StringAtom m_name;
        /// @property @tooltip(Относительная частота варианта внутри слоя)
        float_t m_weight = 1.f;
        /// @property
        /// @customArgs(pick: enabled, filter name: Meshes, relative: resources)
        /// @customArg(filter value: glb,fbx,obj,blend,dae)
        SR_UTILS_NS::Path m_mesh;
        /// @property
        SR_UTILS_NS::Vector<TerrainScatterMeshPart> m_parts;
        /// @property
        SR_UTILS_NS::Vector<TerrainScatterLod> m_lods;
        /// @property @tooltip(Множитель масштаба модели)
        float_t m_scale = 1.f;
        /// @property @tooltip(Сдвиг вдоль оси объекта (метры): поправка, если начало модели не у основания)
        float_t m_verticalOffset = 0.f;

    };

    /// Слой размещения: что ставить (прототипы), где (правила) и как часто (шаг сетки, плотность).
    /// Кандидаты - по одному на ячейку мировой 3D-сетки с шагом spacing, проецируются на поверхность
    /// вдоль "вверх" формы мира. Поэтому набор объектов не зависит от чанка и его LOD: дальний чанк даёт
    /// те же объекты, что и детальный, меняется только высота посадки.
    /// @noCopyable
    class TerrainScatterLayer : public SR_UTILS_NS::Serializable, public SR_HTYPES_NS::RefObject<TerrainScatterLayer> {
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<TerrainScatterLayer>;

    public:
        TerrainScatterLayer();

    public:
        SR_NODISCARD SR_UTILS_NS::StringAtom GetName() const noexcept { return m_name; }
        SR_NODISCARD bool IsEnabled() const noexcept { return m_enabled; }
        SR_NODISCARD bool IsInteractive() const noexcept { return m_interactive; }
        SR_NODISCARD const SR_UTILS_NS::Vector<TerrainScatterPrototype::Ptr>& GetPrototypes() const noexcept { return m_prototypes; }
        SR_NODISCARD const SR_UTILS_NS::Vector<TerrainScatterRule::Ptr>& GetRules() const noexcept { return m_rules; }
        SR_NODISCARD float_t GetSpacing() const noexcept { return m_spacing; }
        SR_NODISCARD float_t GetDensity() const noexcept { return m_density; }
        SR_NODISCARD int64_t GetSeed() const noexcept { return m_seed; }
        SR_NODISCARD uint32_t GetMaxTerrainLod() const noexcept { return m_maxTerrainLod; }
        SR_NODISCARD float_t GetAlignToNormal() const noexcept { return m_alignToNormal; }
        SR_NODISCARD bool IsRandomYaw() const noexcept { return m_randomYaw; }
        SR_NODISCARD float_t GetScaleMin() const noexcept { return m_scaleMin; }
        SR_NODISCARD float_t GetScaleMax() const noexcept { return m_scaleMax; }
        SR_NODISCARD float_t GetEmbed() const noexcept { return m_embed; }
        SR_NODISCARD float_t GetClearance() const noexcept { return m_clearance; }

    private:
        /// @property
        SR_UTILS_NS::StringAtom m_name;
        /// @property
        bool m_enabled = true;
        /// @property @tooltip(Объекты слоя доступны игре: у каждого есть id, их находит FindInstances и подменяет SetOverride)
        bool m_interactive = false;
        /// @property @group(Placement) @tooltip(Шаг сетки кандидатов в метрах: не больше одного объекта на ячейку)
        float_t m_spacing = 8.f;
        /// @property @group(Placement) @tooltip(Вероятность объекта в ячейке до правил [0, 1])
        float_t m_density = 0.5f;
        /// @property @group(Placement)
        int64_t m_seed = 1;
        /// @property @group(Placement) @tooltip(Чанки террейна дальше этого LOD слой не генерируют (мелочь не нужна на дальних чанках))
        uint32_t m_maxTerrainLod = 4;
        /// @property @group(Placement) @tooltip(Свободный радиус объекта (метры): не ставится ближе к объектам предыдущих слоёв и своего слоя)
        float_t m_clearance = 0.f;
        /// @property @group(Placement) @tooltip(Правила перемножаются. Пусто - везде)
        SR_UTILS_NS::Vector<TerrainScatterRule::Ptr> m_rules;

        /// @property @group(Transform) @tooltip(0 - объект стоит по "вверх" мира (деревья), 1 - по нормали поверхности (камни))
        float_t m_alignToNormal = 0.f;
        /// @property @group(Transform)
        bool m_randomYaw = true;
        /// @property @group(Transform)
        float_t m_scaleMin = 0.8f;
        /// @property @group(Transform)
        float_t m_scaleMax = 1.2f;
        /// @property @group(Transform) @tooltip(Насколько утопить объект в землю (метры), чтобы на склонах не висел основанием в воздухе)
        float_t m_embed = 0.2f;

        /// @property
        SR_UTILS_NS::Vector<TerrainScatterPrototype::Ptr> m_prototypes;

    };

    /// Опциональная система размещения объектов на террейне (деревья, камни, кусты...).
    /// Движок даёт механизм: детерминированные кандидаты на поверхности чанков (любого LOD), правила, генерацию
    /// в фоновом потоке, инстансинг, LOD по дистанции с упрощением мешей, отсечение по дистанции и конусу камеры.
    /// Что, где и по каким правилам ставить - решает игра: слои, прототипы и правила лежат в сцене игры.
    /// Объекты не сохраняются: каждый раз выводятся из сида и поверхности.
    /// @noCopyable @noMovable
    class TerrainScatter : public SR_HTYPES_NS::RefObject<TerrainScatter>, public SR_UTILS_NS::Serializable {
        using Super = SR_HTYPES_NS::RefObject<TerrainScatter>;
        SR_CLASS()
    public:
        using Ptr = SR_HTYPES_NS::Ref<TerrainScatter>;

    public:
        TerrainScatter();
        ~TerrainScatter() override;

    public:
        SR_NODISCARD bool IsEnabled() const noexcept { return m_enabled; }

        /// Поток сцены. Меш поверхности чанка (до юбок) - для чанков любого LOD. Пустой меш (или nullptr) - объектов нет
        void OnChunkGenerated(Terrain& terrain, ITerrainChunk& chunk, const SR_HTYPES_NS::Ref<TerrainGrassSourceMeshData>& pMesh, uint8_t lod);
        void OnChunkDeactivated(ITerrainChunk& chunk);
        /// Поток сцены. Объекты чанка не показываются, оставаясь готовыми: место ещё закрывает заменяемый чанк со своими
        void SetChunkSuppressed(const ITerrainChunk& chunk, bool suppressed);
        /// Объекты чанка уже сгенерированы (или их нет). Пока нет - заменяемый чанк держит свои
        SR_NODISCARD bool IsChunkReady(const ITerrainChunk& chunk) const;
        /// Нужна ли поверхность чанка этого LOD хотя бы одному слою
        SR_NODISCARD bool IsLodUsed(uint8_t lod) const;

        void Update(Terrain& terrain, float_t dt);
        /// Останавливает фоновый поток и удаляет рендереры
        void Shutdown();

        /// Перегенерировать объекты всех чанков (после правки слоёв, правил, прототипов)
        /// @method @editorButton
        void Regenerate();

        /// Показанные объекты слоёв, доступных игре, с позицией в [min, max): сгенерированные и заданные SetOverride.
        /// Генерация зависит от поверхности, которую строит GPU, поэтому набор у разных процессов может отличаться
        /// объектами на границах правил - общий набор задаётся через SetOverride
        /// @method @evaluate
        void FindInstances(SR_UTILS_NS::Vector<TerrainScatterInstance>& instances, const SR_MATH_NS::FVector3& min, const SR_MATH_NS::FVector3& max) const;

        /// Меняется при каждом изменении набора FindInstances: результат генерации, видимость чанков, подмены.
        /// Пока он и область те же, прежний результат FindInstances верен
        /// @method @evaluate
        SR_NODISCARD uint64_t GetInstancesRevision() const noexcept { return m_instancesRevision; }

        /// В области [min, max) объекты слоёв, доступных игре, берутся из instances, а не из генерации.
        /// Сгенерированный объект с id из любой подмены тоже скрывается - даже если у этого процесса он попал в соседнюю область.
        /// Область с теми же границами заменяется
        /// @method
        void SetOverride(const SR_MATH_NS::FVector3& min, const SR_MATH_NS::FVector3& max, const SR_UTILS_NS::Vector<TerrainScatterInstance>& instances);
        /// @method
        void RemoveOverride(const SR_MATH_NS::FVector3& min, const SR_MATH_NS::FVector3& max);
        /// @method
        void ClearOverrides();

        /// -1 - нет слоя с таким именем
        /// @method @evaluate
        SR_NODISCARD int32_t FindLayer(SR_UTILS_NS::StringAtom name) const;
        /// -1 - нет прототипа с таким именем
        /// @method @evaluate
        SR_NODISCARD int32_t FindPrototype(int32_t layer, SR_UTILS_NS::StringAtom name) const;
        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::StringAtom GetLayerName(int32_t layer) const;
        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::StringAtom GetPrototypeName(int32_t layer, int32_t prototype) const;

        /// Объект на том же месте с другим прототипом слоя: случайный масштаб и точка посадки сохраняются,
        /// масштаб и сдвиг прототипа берутся у нового. Неверный прототип - объект без изменений
        /// @method @evaluate
        SR_NODISCARD TerrainScatterInstance ChangePrototype(const TerrainScatterInstance& instance, int32_t prototype) const;

    private:
        void MarkInstancesChanged();

        SR_NODISCARD const TerrainScatterPrototype* FindPrototypePtr(int32_t layer, int32_t prototype) const;
        struct PrototypeSnapshot {
            float_t weight = 0.f;
            float_t scale = 1.f;
            float_t verticalOffset = 0.f;
        };

        struct LayerSnapshot {
            bool enabled = false;
            bool interactive = false;
            /// Часть id объектов слоя: от имени, чтобы id не менялись при перестановке слоёв
            uint64_t key = 0;
            float_t spacing = 8.f;
            float_t density = 0.f;
            uint32_t seed = 0;
            uint32_t maxTerrainLod = 0;
            float_t clearance = 0.f;
            float_t alignToNormal = 0.f;
            bool randomYaw = true;
            float_t scaleMin = 1.f;
            float_t scaleMax = 1.f;
            float_t embed = 0.f;
            float_t totalWeight = 0.f;
            /// Правила читаются из фонового потока. Копия списка держит их живыми, даже если слой правят в редакторе
            SR_UTILS_NS::Vector<TerrainScatterRule::Ptr> rules;
            SR_UTILS_NS::Vector<PrototypeSnapshot> prototypes;
        };

        struct Settings final : public SR_HTYPES_NS::RefObject<Settings> {
            using Super = SR_HTYPES_NS::RefObject<Settings>;
            Settings() { }

            SR_UTILS_NS::Vector<LayerSnapshot> layers;
            bool isSphere = false;
            SR_MATH_NS::FVector3 sphereCenter;
            uint32_t maxInstancesPerChunk = 0;
            float_t maxClearance = 0.f;
        };
        using SettingsPtr = SR_HTYPES_NS::Ref<Settings>;

        using SourceMeshPtr = SR_HTYPES_NS::Ref<TerrainGrassSourceMeshData>;

        /// Инстансы одного прототипа слоя в чанке (координаты террейна)
        struct Group {
            uint16_t layer = 0;
            uint16_t prototype = 0;
            SR_UTILS_NS::Vector<TerrainScatterInstanceGPU> instances;
            /// id инстансов слоя, доступного игре (параллельно instances), у остальных слоёв пусто
            SR_UTILS_NS::Vector<uint64_t> ids;
        };

        struct Override {
            SR_MATH_NS::FVector3 min;
            SR_MATH_NS::FVector3 max;
            SR_UTILS_NS::Vector<TerrainScatterInstance> instances;
        };

        struct Task {
            uint64_t generation = 0;
            /// Только ключ, в фоновом потоке не разыменовывается
            const ITerrainChunk* pChunk = nullptr;
            SourceMeshPtr pMesh;
            uint8_t lod = 0;
            SettingsPtr pSettings;
            /// Границы чанка в координатах террейна, для выбора ближайшей задачи
            SR_MATH_NS::FVector3 boundsMin;
            SR_MATH_NS::FVector3 boundsMax;
        };

        struct Result {
            uint64_t generation = 0;
            const ITerrainChunk* pChunk = nullptr;
            SR_UTILS_NS::Vector<Group> groups;
            SR_MATH_NS::AABB bounds;
        };

        struct ChunkEntry {
            uint64_t generation = 0;
            bool hasResult = false;
            bool isVisible = false;
            bool isSuppressed = false;
            SR_UTILS_NS::Vector<Group> groups;
            SR_MATH_NS::AABB bounds;
        };

        /// Рендереры одного прототипа слоя: [LOD][часть модели]
        struct PrototypeSlot {
            float_t maxDistance = 0.f;
            SR_UTILS_NS::Vector<float_t> lodDistances;
            SR_UTILS_NS::Vector<SR_UTILS_NS::Vector<SR_HTYPES_NS::Ref<TerrainScatterRenderer>>> renderers;
            /// Видимые инстансы по LOD, собираются в RebuildVisible
            SR_UTILS_NS::Vector<SR_UTILS_NS::Vector<TerrainScatterInstanceGPU>> lists;
        };

        void StartWorker();
        void StopWorker();
        bool WorkerStep();

        SR_NODISCARD SettingsPtr MakeSettings(const Terrain& terrain) const;
        SR_NODISCARD static Result Generate(const Settings& settings, const Task& task);

        SR_NODISCARD uint64_t CalculateStructureHash() const;
        void BuildSlots(Terrain& terrain);
        void DestroySlots();

        void ApplyResults();
        void UpdateVisibility();
        void RebuildVisible(const Terrain& terrain);

        /// Подмены, область которых пересекает bounds
        void CollectOverlappingOverrides(const SR_MATH_NS::AABB& bounds, SR_UTILS_NS::Vector<uint32_t>& overlapping) const;
        SR_NODISCARD bool IsOverridden(const SR_MATH_NS::FVector3& position, uint64_t id, const SR_UTILS_NS::Vector<uint32_t>& overlapping) const;
        void RebuildOverrideIds();

    private:
        /// @property
        bool m_enabled = true;
        /// @property
        SR_UTILS_NS::Vector<TerrainScatterLayer::Ptr> m_layers;

        /// @property @group(Render) @tooltip(Пересобирать видимые объекты, когда наблюдатель сместился дальше этого (метры))
        float_t m_rebuildDistance = 4.f;
        /// @property @group(Render) @tooltip(Отсекать чанки по конусу камеры (с запасом - для теней от объектов за кадром))
        bool m_frustumCulling = true;
        /// @property @group(Render) @tooltip(Запас угла отсечения в градусах)
        float_t m_cullMarginDegrees = 35.f;
        /// @property @group(Render) @tooltip(Ограничение числа объектов одного чанка)
        uint32_t m_maxInstancesPerChunk = 200000;

        /// @property @group(Stats) @readOnly @dontSave
        uint32_t m_totalInstances = 0;
        /// @property @group(Stats) @readOnly @dontSave
        uint32_t m_drawnInstances = 0;

    private:
        SR_HTYPES_NS::FlatHashMap<const ITerrainChunk*, ChunkEntry> m_entries;
        uint64_t m_generationCounter = 0;

        std::mutex m_queueMutex;
        SR_UTILS_NS::Vector<Task> m_tasks;
        /// Наблюдатель на последнем кадре (под m_queueMutex)
        SR_MATH_NS::FVector3 m_queueObserver;
        /// Снимок настроек общий для задач одного кадра, сбрасывается в Update: правки в инспекторе применяются со следующего кадра
        SettingsPtr m_pFrameSettings;
        SR_UTILS_NS::Vector<Result> m_results;
        SR_HTYPES_NS::Thread::Ptr m_worker = nullptr;
        std::atomic<bool> m_stopWorker = false;

        SR_UTILS_NS::Vector<Override> m_overrides;
        SR_HTYPES_NS::FlatHashSet<uint64_t> m_overrideIds;

        SR_UTILS_NS::GameObject::Ptr m_root;
        SR_UTILS_NS::Vector<PrototypeSlot> m_slots;
        /// Индекс первого слота слоя в m_slots
        SR_UTILS_NS::Vector<uint32_t> m_layerSlotOffsets;
        uint64_t m_structureHash = 0;

        bool m_isVisibleDirty = true;
        uint64_t m_instancesRevision = 0;
        bool m_isRegenerateRequested = false;
        SR_MATH_NS::FVector3 m_lastObserverPosition = SR_MATH_NS::FVector3(SR_FLOAT_MAX);
        SR_MATH_NS::FVector3 m_lastObserverDirection;

    };
}

#endif //SR_ENGINE_WORLD_TERRAIN_SCATTER_H

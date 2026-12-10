//
// Created by Monika on 08.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_SYSTEM_H
#define SR_ENGINE_WORLD_WATER_SYSTEM_H

#include <Engine/World/Terrain.h>
#include <Engine/World/TerrainChunkDataMarchingCubesGenerator.h>
#include <Engine/World/TerrainDensityQueries.h>
#include <Engine/World/WaterBlock.h>
#include <Engine/World/WaterDrops.h>
#include <Engine/World/WaterFlood.h>
#include <Engine/World/WaterLakes.h>
#include <Engine/World/WaterMeshes.h>
#include <Engine/World/WaterProjectiles.h>
#include <Engine/World/WaterSimulation.h>
#include <Engine/World/WaterSimulationWorker.h>
#include <Engine/World/WaterSplashes.h>
#include <Engine/World/WaterStore.h>
#include <Engine/World/WaterSurface.h>
#include <Engine/World/WaterUnderwater.h>

#include <Utils/ECS/Component.h>
#include <Utils/Types/FlatHashMap.h>
#include <Utils/Types/RawPointerHolder.h>

namespace SR_CORE_NS {
    /// Вода на террейне (компонент на объекте с Terrain). Водоёмы задаёт игра двумя функциями:
    /// - компьют waterShader (те же константы, что у шейдера плотности) пишет на точку в SSBO values три float: глубину под
    ///   поверхностью водоёма в метрах (SR_WATER_NO_DEPTH - у точки нет уровня водоёма), 1, если точка внутри водоёма
    ///   без правок плотности (0 - вне его: вода сюда только заливается), и номер водоёма конечного объёма (целое, 0 -
    ///   уровень постоянный, как у океана);
    /// - хук шейдера поверхности (Water/water-surface.srsl) с тем же уровнем, границей и номером водоёма.
    /// Водоём конечного объёма мелеет: вода, ушедшая из него в симуляцию, опускает его уровень по кривой объёма (WaterLakes).
    /// Вокруг наблюдателя блоки воды считаются запросами плотности (TerrainDensityQueries) и пересчитываются после правок.
    /// В блоке без правок вода стоит в пустых точках водоёма ниже уровня. В блоке с правками - в пустых точках, связанных
    /// пустыми точками с водой водоёма, ниже уровня этого водоёма (заливка, WaterFlood), поэтому канава от берега
    /// заполняется на любом удалении, а яма в стороне сухая.
    /// С simulate правка плотности загруженного блока не заливает его сразу, а включает в нём симуляцию: вода течёт в
    /// выкопанное из водоёма (резервуар постоянного уровня), падает и растекается; затихший блок засыпает с её результатом.
    /// Оторвавшаяся от опоры вода уходит из сетки и летит каплей (WaterProjectiles, шары - WaterDrops), а упав,
    /// возвращается в клетки у места удара.
    /// Уснувший блок симуляции выгружается вместе с остальными, его масса остаётся в WaterStore до новой загрузки.
    /// Вода симуляции и водоёмы конечного объёма сохраняются и загружаются целиком (SaveState, LoadState).
    /// Тик симуляции идёт в рабочем потоке (WaterSimulationWorker) от конца Update до следующего: пока он идёт, блоки воды и
    /// симуляция не меняются.
    /// С meshMaterial воду блоков симуляции рисует их меш (WaterMeshes), сетка колец в этих блоках отбрасывается.
    /// Поверхность - сетка колец вокруг наблюдателя (WaterSurface), вершины ставит на уровень воды шейдер материала
    /// surfaceMaterial; где заливка разошлась с водоёмом, шейдер берёт её результат по столбцам блоков с правками.
    /// Камера под водой - объём вокруг неё с материалом underwaterMaterial (WaterUnderwater).
    /// @category(World)
    class WaterSystem : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        SR_CLASS()
    public:
        ~WaterSystem() override;

        void Update(float_t dt) override;
        void OnEnable() override;
        void OnDisable() override;
        void OnDestroy() override;

        SR_NODISCARD bool ExecuteInEditMode() const override { return true; }

        /// Глубина мировой точки под поверхностью водоёма в метрах: > 0 - ниже поверхности, SR_WATER_NO_DEPTH - водоёма
        /// нет или блок не загружен. Ниже уровня бывает и сухо (яма в стороне от воды) - см. IsUnderwater
        /// @method @evaluate
        SR_NODISCARD float_t GetDepthAt(const SR_MATH_NS::FVector3& position) const;
        /// Заполненность водой мировой точки, 0..1
        /// @method @evaluate
        SR_NODISCARD float_t GetFillAt(const SR_MATH_NS::FVector3& position) const;
        /// @method @evaluate
        SR_NODISCARD bool IsUnderwater(const SR_MATH_NS::FVector3& position) const;
        /// Расстояние по лучу (мировые координаты) до поверхности воды, -1 - не попал. Из воды - 0
        /// @method @evaluate
        SR_NODISCARD float_t RayCast(const SR_MATH_NS::FVector3& origin, const SR_MATH_NS::FVector3& direction, float_t maxDistance) const;
        /// Камера наблюдателя террейна в воде (по прошлому Update)
        /// @method @evaluate
        SR_NODISCARD bool IsCameraUnderwater() const;
        /// Скорость течения воды в мировой точке (м/с, мировые оси) по последнему тику симуляции; вне её - ноль
        /// @method @evaluate
        SR_NODISCARD SR_MATH_NS::FVector3 GetFlowAt(const SR_MATH_NS::FVector3& position) const;

        /// Включённая вода, блоки которой знают мировую точку (глубину под водоёмом или воду симуляции). Только поток сцены
        SR_NODISCARD static WaterSystem* FindAt(const SR_MATH_NS::FVector3& position);

        SR_NODISCARD const WaterBlock* FindBlock(const SR_MATH_NS::IVector3& coord) const;
        SR_NODISCARD uint32_t GetBlocksCount() const noexcept { return static_cast<uint32_t>(m_blocks.size()); }
        /// Блоков воды в симуляции (не уснувших)
        /// @method @evaluate
        SR_NODISCARD uint32_t GetActiveBlocksCount() const noexcept { return static_cast<uint32_t>(m_simulation.GetBlocks().size()); }
        /// Налить воду (м³ в объёмах клетки) в точку сетки у мировой точки; false - блок там не загружен
        /// @method
        bool AddWater(const SR_MATH_NS::FVector3& position, float_t volume);
        /// Отладка симуляции: активные блоки и клетка с наибольшим потоком в каждом, с соседями
        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::String GetSimulationInfo() const;
        /// Отладка водоёмов конечного объёма: исходный уровень, ушедший объём, опускание, ход обмера
        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::String GetLakesInfo() const;
        /// Отладка блока воды у мировой точки: признаки, уровень поверхности для шейдера колец, версия
        /// @method @evaluate
        SR_NODISCARD SR_UTILS_NS::String GetBlockInfo(const SR_MATH_NS::FVector3& position) const;
        /// Выгруженных блоков с водой симуляции
        /// @method @evaluate
        SR_NODISCARD uint32_t GetStoredBlocksCount() const noexcept { return static_cast<uint32_t>(m_store.GetBlocksCount()); }
        /// Летящих капель
        /// @method @evaluate
        SR_NODISCARD uint32_t GetProjectilesCount() const noexcept { return static_cast<uint32_t>(m_projectiles.GetProjectiles().size()); }

        /// Вода симуляции (загруженная и выгруженная) и водоёмы конечного объёма; остальная вода считается по террейну
        void WriteState(SR_HTYPES_NS::Marshal& marshal);
        /// Заменяет воду симуляции и водоёмы записанными WriteState; блоки воды загружаются заново. false - данные
        /// испорчены, состояние не меняется
        bool ReadState(SR_HTYPES_NS::Marshal& marshal);
        /// WriteState в base64
        /// @method
        SR_UTILS_NS::String SaveState();
        /// ReadState из base64 SaveState
        /// @method
        bool LoadState(const SR_UTILS_NS::String& state);

    private:
        SR_NODISCARD Terrain* GetTerrain() const;
        SR_NODISCARD WaterBlock* FindMutableBlock(const SR_MATH_NS::IVector3& coord);

        void UpdateDensityChanges(Terrain& terrain);
        void CollectEditBlocks(const Terrain& terrain, const SR_MATH_NS::IVector3& center);
        SR_NODISCARD bool IsNearEditBlock(const SR_MATH_NS::IVector3& coord) const;
        void RequestBlocks(Terrain& terrain, const SR_MATH_NS::IVector3& center);
        bool RequestBlock(Terrain& terrain, const SR_MATH_NS::IVector3& coord);
        void ReleaseFarBlocks(const SR_MATH_NS::IVector3& center);
        /// Блок нужен блокам воды: рядом с наблюдателем, с правками или с активной симуляцией
        SR_NODISCARD bool IsBlockWanted(const SR_MATH_NS::IVector3& coord, const SR_MATH_NS::IVector3& center) const;
        /// Вода блока при выгрузке идёт в WaterStore: блок симуляции и его сосед с правками и заливкой
        SR_NODISCARD bool IsStoredWater(const WaterBlock& block) const;
        void StoreBlock(const WaterBlock& block);
        /// Масса точек блока в WaterSimulation::UNIT: из симуляции, уснувшая или по заполненности и уровню
        void GetBlockMass(const WaterBlock& block, WaterStore::Mass& mass) const;
        /// Водоёмы конечного объёма в блоке с их применённым опусканием
        void GetBlockLakes(const WaterBlock& block, SR_UTILS_NS::Vector<WaterStoredLake>& lakes) const;
        /// Только что запрошенный блок получает воду из WaterStore: уснувшим блоком симуляции, а если с сохранения опустился
        /// его водоём - активным
        void RestoreStoredBlock(const Terrain& terrain, WaterBlock& block, WaterStore::Mass& mass, const SR_UTILS_NS::Vector<WaterStoredLake>& lakes);
        void ApplyQueryResult(Terrain& terrain, const TerrainDensityQueryResult& result);
        /// Вода точки по глубине, грунту и признакам водоёма: источник, заполненность и уровень (без keepsFlood)
        void UpdatePointWater(WaterBlock& block, int32_t index, float_t voxelHeight, bool keepsFlood) const;

        /// Обмер ложа водоёмов и их уровни у блоков воды
        void UpdateLakes(Terrain& terrain, float_t dt);
        void SurveyLakes(Terrain& terrain);
        /// Блок воды или результат запроса в обмер водоёма
        void SurveyLoadedBlock(const Terrain& terrain, WaterLake& lake, const WaterBlock& block);
        void SurveyQueryResult(const Terrain& terrain, const TerrainDensityQueryResult& result);
        /// Опускание уровня водоёма в блоки воды и симуляцию
        void ApplyLakeLevel(const Terrain& terrain, WaterLake& lake);
        struct LakeJob;
        /// Задание ApplyLakeLevel: глубина и вода точек одного блока
        void ApplyLakeLevelToBlock(LakeJob& job, uint32_t lakeId, float_t delta, float_t voxelHeight) const;
        /// Задание ApplyLakeLevel: резервуары и масса блока симуляции
        void ApplyLakeLevelToSimulation(LakeJob& job, uint32_t lakeId) const;
        /// Опускание уровня водоёма, применённое к блокам (м)
        SR_NODISCARD float_t GetLakeDrop(uint32_t id) const;

        void UpdateFlood(const Terrain& terrain);
        /// Загружены блоки с правками и все их соседи, через которые может прийти вода
        SR_NODISCARD bool IsFloodReady(const Terrain& terrain) const;
        SR_NODISCARD bool IsBlockAvailable(const Terrain& terrain, const SR_MATH_NS::IVector3& coord) const;
        /// Заливка блоков с правками и их уровни, столбцы поверхности и границы симуляции
        void Flood(const Terrain& terrain);

        /// true - пора тика симуляции
        SR_NODISCARD bool UpdateSimulation(Terrain& terrain, float_t dt);
        SR_NODISCARD float_t GetSimulationStep() const;
        /// Тик и (или) постройка мешей в рабочем потоке; без потоков - сразу
        void StartSimulationTick(bool isTick, bool isMeshes);
        void WaitSimulationTick() const;
        /// Ждёт тик, если он идёт, и применяет его результат: после этого блоки воды и симуляцию можно менять
        void FinishSimulationTick(Terrain& terrain);
        /// Работа рабочего потока: меши, затем тик
        void RunSimulationJob();
        /// Результат тика: вода изменившихся блоков, уснувшие и разбуженные блоки
        void ApplySimulationTick(const Terrain& terrain);
        void StopSimulationWorker();
        /// Включает блок в симуляцию; уже активный только обновляет грунт и резервуары, его вода остаётся
        void ActivateSimulationBlock(WaterBlock& block);
        /// Грунт и резервуары блока симуляции из блока воды; isNew - и масса
        void FillSimulationBlock(const WaterBlock& block, WaterSimulationBlock& simulationBlock, bool isNew) const;
        struct SimulationView;
        /// В рабочем потоке после тика: вода изменившихся блоков симуляции в виде блоков воды (m_simulationViews)
        void StageSimulationBlocks();
        void StageSimulationBlock(SimulationView& view) const;
        void StageBlockWater(SimulationView& view, const WaterSimulationBlock& simulationBlock, const WaterBlock& block) const;
        /// Вода блока из результата симуляции: заполненность, уровни, столбцы поверхности
        void ApplySimulationBlock(const Terrain& terrain, WaterBlock& block, const SimulationView& view);
        /// job(i) для i в [0, count) в рабочем потоке и его помощниках; из потока сцены - только пока тика нет
        void RunParallel(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job);
        /// Функции границы, заданий и работы рабочего потока
        void EnsureSimulationFunctions();
        /// Клетка сетки вне симуляции для WaterSimulation: вода водоёма и неуснувшей заливки - резервуар
        bool GetSimulationBoundary(const SR_MATH_NS::IVector3& point, WaterSimulationBoundaryCell& cell) const;
        /// Масса воды точки блока в объёмах клетки, с давлением по её уровню
        SR_NODISCARD float_t GetPointMass(const WaterBlock& block, int32_t index) const;
        /// Сосед блока - в симуляции или с её результатом, в том числе выгруженным
        SR_NODISCARD bool IsNearSimulatedBlock(const SR_MATH_NS::IVector3& coord) const;
        SR_NODISCARD bool IsNearActiveSimulation(const SR_MATH_NS::IVector3& coord) const;

        /// Полёт капель: только читает блоки воды, поэтому идёт и во время тика; упавшие копятся в m_landedProjectiles
        void FlyProjectiles(const Terrain& terrain, float_t dt);
        /// Масса упавших капель - в сетку; между тиками
        void LandProjectiles(const Terrain& terrain);
        /// Масса капли - в клетки шара её объёма, лежащего на месте удара; false - свободных загруженных клеток нет
        bool InsertProjectile(const Terrain& terrain, const WaterProjectile& projectile);
        SR_NODISCARD SR_MATH_NS::FVector3 GetProjectileGravity(const Terrain& terrain, const SR_MATH_NS::FVector3& position) const;
        /// WaterProjectiles::CollisionFunction по блокам воды: опора - грунт или вода в клетке
        bool CollideProjectile(const Terrain& terrain, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, SR_MATH_NS::FVector3& hit, bool& isWaiting) const;

        /// Меши, поверхность и толща у камеры по текущим блокам воды; не меняет блоки, поэтому идёт и во время тика
        void UpdateView(Terrain& terrain, const SR_MATH_NS::IVector3& center, float_t dt);
        /// Камера в воде: признак для игры и толща у камеры
        void UpdateUnderwater(Terrain& terrain);

        SR_NODISCARD float_t GetLocalDepth(const Terrain& terrain, const SR_MATH_NS::FVector3& local) const;
        SR_NODISCARD float_t GetLocalFill(const Terrain& terrain, const SR_MATH_NS::FVector3& local) const;
        /// Высота (как у Height) верха воды верхней мокрой клетки не дальше distance под точкой; false - воды там нет
        SR_NODISCARD bool FindSurfaceBelow(const Terrain& terrain, const SR_MATH_NS::FVector3& local, float_t distance, float_t& surface) const;
        SR_NODISCARD SR_MATH_NS::FVector3 GetLocalFlow(const Terrain& terrain, const SR_MATH_NS::FVector3& local) const;

        SR_NODISCARD static SR_UTILS_NS::Vector<WaterSystem*>& GetActiveSystems();
        void Register();
        void Unregister();

    private:
        /// @property @tooltip(Компьют уровня воды: константы - как у шейдера плотности террейна, в SSBO values на точку - глубина под поверхностью водоёма в метрах или -1e6 и 1 внутри водоёма / 0 вне его)
        /// @customArgs(pick: enabled, filter name: Shader, relative: resources)
        /// @customArg(filter value: srsl)
        SR_UTILS_NS::Path m_waterShader;
        /// @property @tooltip(Материал поверхности воды: шейдер на основе Engine/Shaders/Water/water-surface.srsl)
        /// @customArgs(pick: enabled, filter name: Material, relative: resources)
        /// @customArg(filter value: mat)
        SR_UTILS_NS::Path m_surfaceMaterial;
        /// @property @tooltip(Материал меша воды блоков симуляции: шейдер на основе Engine/Shaders/Water/water-surface.srsl с meshMode = 1; без него вода симуляции рисуется сеткой колец по столбцам блоков)
        /// @customArgs(pick: enabled, filter name: Material, relative: resources)
        /// @customArg(filter value: mat)
        SR_UTILS_NS::Path m_meshMaterial;
        /// @property @tooltip(Материал летящих капель воды: шейдер на основе Engine/Shaders/Water/water-surface.srsl с meshMode = 2; без него капли рисуются материалом меша)
        /// @customArgs(pick: enabled, filter name: Material, relative: resources)
        /// @customArg(filter value: mat)
        SR_UTILS_NS::Path m_dropMaterial;
        /// @property @tooltip(Материал толщи воды вокруг камеры под водой: шейдер на основе Engine/Shaders/Water/water-underwater.srsl)
        /// @customArgs(pick: enabled, filter name: Material, relative: resources)
        /// @customArg(filter value: mat)
        SR_UTILS_NS::Path m_underwaterMaterial;
        /// @property @tooltip(Префаб брызг в местах падения струй: ParticleSystem на корне, с моделированием в мировых координатах; частицы рождаются в точках удара, ось Y эмиттера - "вверх")
        /// @customArgs(pick: enabled, filter name: Prefab, relative: resources)
        /// @customArg(filter value: prefab)
        SR_UTILS_NS::Path m_splashPrefab;
        /// @property @range(0, 1000) @tooltip(Частиц брызг на кубометр упавшей воды)
        float_t m_splashRate = 10.f;
        /// @property @tooltip(Слой объекта поверхности: полупрозрачный слой рисуется поверх сцены после объёмных эффектов)
        SR_UTILS_NS::StringAtom m_surfaceLayer = "Water";
        /// @property @tooltip(Слой толщи воды у камеры: полупрозрачный, рисуется после слоя поверхности)
        SR_UTILS_NS::StringAtom m_underwaterLayer = "Underwater";
        /// @property @range(0, 8) @tooltip(Блоки воды загружаются в кубе с таким радиусом в блоках вокруг наблюдателя)
        uint32_t m_blocksRadius = 2;
        /// @property @range(0, 64) @tooltip(Блоки с правками плотности и их соседи в таком радиусе в блоках загружаются для заливки и поверхности; дальше выкопанное ниже уровня выглядит залитым)
        uint32_t m_floodRadius = 24;
        /// @property @range(1, 16) @tooltip(Сколько запросов блоков может быть на GPU одновременно)
        uint32_t m_maxQueriesInFlight = 4;
        /// @property @group(Simulation) @tooltip(Правка плотности включает симуляцию воды в блоке: вода течёт в выкопанное, а не заливает его сразу)
        bool m_simulate = true;
        /// @property @group(Simulation) @range(1, 60) @tooltip(Тиков симуляции воды в секунду)
        float_t m_simulationRate = 20.f;
        /// @property @group(Surface) @range(8, 512) @tooltip(Колец сетки поверхности от наблюдателя до surfaceDistance)
        uint32_t m_surfaceRings = 96;
        /// @property @group(Surface) @range(8, 1024) @tooltip(Вершин в кольце сетки поверхности)
        uint32_t m_surfaceSegments = 160;
        /// @property @group(Surface) @tooltip(Радиус первого кольца сетки поверхности в метрах; кольца растут геометрически)
        float_t m_surfaceInnerRadius = 0.5f;
        /// @property @group(Surface) @tooltip(Радиус последнего кольца сетки поверхности в метрах по поверхности)
        float_t m_surfaceDistance = 12000.f;

    private:
        struct DirtyBlock {
            SR_MATH_NS::IVector3 coord;
            /// результат запроса с плотностью не старше этой ревизии снимает пометку
            uint64_t densityRevision = 0;
        };

        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>> m_blocks;
        /// Блоки, плотность которых изменилась после расчёта; старые данные остаются до нового результата
        SR_UTILS_NS::Vector<DirtyBlock> m_dirtyBlocks;
        /// Блоки с правками плотности в радиусе заливки, по прошлому Update
        SR_HTYPES_NS::FlatHashSet<SR_MATH_NS::IVector3> m_editBlocks;
        TerrainDensityQueries m_queries;
        uint64_t m_densityRevision = 0;
        uint64_t m_nextVersion = 0;

        WaterFlood m_flood;
        bool m_isFloodDirty = false;

        WaterLakes m_lakes;
        /// Время с прошлого применения уровней водоёмов
        float_t m_lakeApplyTime = 0.f;

        struct LakeJob {
            WaterBlock* pBlock = nullptr;
            /// блок в симуляции, если он в ней и у него есть точки водоёма
            WaterSimulationBlock* pSimulationBlock = nullptr;
            /// точки водоёма у его поверхности, вода которых меняется со сменой уровня
            SR_UTILS_NS::Vector<int32_t> points;
            /// точки, переставшие быть водой водоёма
            SR_UTILS_NS::Vector<int32_t> lostSources;
            bool hasLakePoints = false;
            /// блок спал: в симуляцию он идёт целиком, со своей массой
            bool isNewSimulation = false;
        };
        /// Задания ApplyLakeLevel: первые m_lakeJobsCount, остальные хранят память
        SR_UTILS_NS::Vector<LakeJob> m_lakeJobs;
        uint32_t m_lakeJobsCount = 0;

        WaterSimulation m_simulation;
        WaterSimulation::BoundaryFunction m_simulationBoundary;
        /// Блоки тика - заданиями рабочего потока и его помощников
        SR_HTYPES_NS::Function<void(uint32_t count, const SR_HTYPES_NS::Function<void(uint32_t)>& job)> m_simulationParallel;
        WaterSimulationWorker m_worker;
        /// Накопленное время до следующего тика симуляции
        float_t m_simulationTime = 0.f;
        /// Тик запущен и его результат ещё не применён
        bool m_isTickInFlight = false;
        /// Состав запущенной работы рабочего потока
        bool m_isTickPending = false;
        bool m_isMeshJobPending = false;
        /// Размер вокселя и частота тиков для работы рабочего потока: свойства компонента меняются в потоке сцены
        float_t m_jobVoxelHeight = 1.f;
        float_t m_jobSimulationRate = 20.f;

        /// Вода блока симуляции после тика, посчитанная в рабочем потоке; поток сцены только переносит её в блок воды
        struct SimulationView {
            SR_MATH_NS::IVector3 coord;
            std::array<uint8_t, WaterBlock::VOLUME> fill = { };
            std::array<float_t, WaterBlock::VOLUME> level = { };
            std::array<int8_t, WaterBlock::VOLUME * 3> flow = { };
            float_t surfaceLevel = 0.f;
            bool hasWater = false;
            /// блок воды и блок симуляции были на месте
            bool isValid = false;
            /// высоты поверхности в неполных клетках
            SR_UTILS_NS::Vector<float_t> surfaceLevelSamples;
        };
        /// Первые m_simulationViewsCount - результат последнего тика
        SR_UTILS_NS::Vector<SimulationView> m_simulationViews;
        uint32_t m_simulationViewsCount = 0;

        WaterProjectiles m_projectiles;
        /// Капли, упавшие во время тика: их масса ждёт его конца
        SR_UTILS_NS::Vector<WaterProjectile> m_landedProjectiles;
        /// Блоки капель: они и соседи загружаются и не выгружаются
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_projectileBlocks;
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_landingPoints;
        /// Отрыв капель в рабочем потоке: размер клетки ставит поток сцены
        WaterProjectiles::Settings m_jobProjectileSettings;

        WaterStore m_store;
        /// Блоки, выгружаемые в этом Update
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_releasedBlocks;
        /// Масса и водоёмы блока по пути в WaterStore и из него
        WaterStore::Mass m_storeMass = { };
        SR_UTILS_NS::Vector<WaterStoredLake> m_storeLakes;
        /// Блок симуляции вне её, по которому вода восстановленного уснувшего блока считается так же, как после тика
        SR_UTILS_NS::RawPointerHolder<WaterSimulationBlock> m_pRestoreBlock;
        SimulationView m_restoreView;

        WaterMeshes m_meshes;
        WaterDrops m_drops;
        WaterSplashes m_splashes;
        WaterSurface m_surface;
        WaterUnderwater m_underwater;
        bool m_isCameraUnderwater = false;
        bool m_isRegistered = false;

    };
}

#endif //SR_ENGINE_WORLD_WATER_SYSTEM_H

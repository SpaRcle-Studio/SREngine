//
// Created by Monika on 08.12.2026.
//

#ifndef SR_ENGINE_WORLD_WATER_SYSTEM_H
#define SR_ENGINE_WORLD_WATER_SYSTEM_H

#include <Engine/World/Terrain.h>
#include <Engine/World/TerrainChunkDataMarchingCubesGenerator.h>
#include <Engine/World/TerrainDensityQueries.h>
#include <Engine/World/WaterSimulation.h>
#include <Engine/World/WaterMeshBuilder.h>
#include <Engine/World/WaterLakes.h>

#include <Utils/Common/Vertices.h>
#include <Utils/ECS/Component.h>
#include <Utils/ECS/GameObject.h>
#include <Utils/Types/FlatHashMap.h>
#include <Utils/Types/RawPointerHolder.h>
#include <Utils/Types/Thread.h>

namespace SR_GTYPES_NS {
    class ProceduralMesh;
}

namespace SR_CORE_NS {
    /// Глубина под поверхностью водоёма в точке без водоёма или вне загруженных блоков
    static constexpr float_t SR_WATER_NO_DEPTH = -1e6f;
    /// Сколько блоков с правками шейдер поверхности различает поточечно (размер массивов ShaderGlobals)
    static constexpr uint32_t SR_WATER_MAX_SURFACE_BLOCKS = 64;
    /// Наибольшая скорость течения (м/с), которую хранит WaterBlock::flow
    static constexpr float_t SR_WATER_MAX_FLOW = 4.f;

    /// Вода в блоке правок плотности террейна: SR_TERRAIN_EDIT_BLOCK_SIZE^3 точек сетки LOD0, индекс (z * size + y) * size + x
    struct WaterBlock {
        static constexpr int32_t SIZE = SR_TERRAIN_EDIT_BLOCK_SIZE;
        static constexpr int32_t VOLUME = SIZE * SIZE * SIZE;

        SR_MATH_NS::IVector3 coord;
        /// заполненность точки водой, 255 - полная
        std::array<uint8_t, VOLUME> fill = { };
        /// 1 - вода в точке есть и без правок плотности: отсюда она заливает выкопанное
        std::array<uint8_t, VOLUME> source = { };
        /// глубина точки под поверхностью своего водоёма (м), выше поверхности - отрицательная, SR_WATER_NO_DEPTH - водоёма нет
        std::array<float_t, VOLUME> depth = { };
        /// верх грунта в клетке точки от её центра, 0..255 на [-воксель/2, воксель/2]: сейчас и без правок плотности
        std::array<uint8_t, VOLUME> ground = { };
        std::array<uint8_t, VOLUME> originalGround = { };
        /// высота точки (м): расстояние до центра сферы или Y плоского мира
        std::array<float_t, VOLUME> height = { };
        /// высота поверхности воды в точке с fill > 0, в тех же единицах, что height: в выкопанном - уровень источника заливки
        std::array<float_t, VOLUME> level = { };
        /// номер уровня заливки, занявшей точку (WaterSystem::FloodLevel); 0 - не занята
        std::array<uint16_t, VOLUME> floodGroup = { };
        /// течение в точке блока симуляции по последнему тику, оси сетки: x, y, z подряд, 127 - SR_WATER_MAX_FLOW м/с
        std::array<int8_t, VOLUME * 3> flow = { };
        /// водоём конечного объёма, уровень которого у точки (WaterLakes); 0 - уровень постоянный или водоёма нет
        std::array<uint32_t, VOLUME> lake = { };
        /// 1 - точка внутри водоёма (второе значение waterShader)
        std::array<uint8_t, VOLUME> inside = { };
        /// водоём конечного объёма, точки которого есть в блоке; 0 - таких нет
        uint32_t lakeId = 0;
        /// растёт при каждом изменении блока
        uint64_t version = 0;
        /// Terrain::GetDensityRevision плотности, по которой посчитан блок
        uint64_t densityRevision = 0;
        /// номер игрока, симулирующего блок; 0 - блок не симулируется
        uint32_t owner = 0;
        /// В запросе блока были правки плотности: вода в нём - только связанная с водоёмом (заливка)
        bool isTouched = false;
        /// Заливка блока с правками посчитана при загруженных соседях; до неё fill - прежний результат или пусто
        bool isFlooded = false;
        /// Вода блока - результат симуляции (WaterSimulation), активной или уснувшей: заливка его не трогает, блок не выгружается
        bool isSimulated = false;
        /// Масса уснувшего блока симуляции (WaterSimulation::UNIT): по fill она восстанавливалась бы с округлением, и тонкий
        /// слой таял бы с каждым пробуждением
        SR_UTILS_NS::RawPointerHolder<std::array<int32_t, VOLUME>> sleepingMass;
        bool hasWater = false;
        /// Есть пустые точки внутри водоёма ниже его уровня: без поточечных данных шейдер поверхности поставил бы здесь воду
        bool hasZoneWater = false;
        /// Вода у поверхности водоёма по столбцам для шейдера поверхности (WaterSystem::BuildSurfaceColumns)
        std::array<float_t, 16> surfaceWords = { };
        int32_t surfaceAxis = 0;
        /// высота поверхности воды блока для шейдера поверхности; 0 - в блоке нет воды, уровень - водоёма из шейдера
        float_t surfaceLevel = 0.f;
        bool hasSurface = false;
    };

    /// Вода на террейне (компонент на объекте с Terrain). Водоёмы задаёт игра двумя функциями:
    /// - компьют waterShader (те же константы, что у шейдера плотности) пишет на точку в SSBO values три float: глубину под
    ///   поверхностью водоёма в метрах (SR_WATER_NO_DEPTH - у точки нет уровня водоёма), 1, если точка внутри водоёма
    ///   без правок плотности (0 - вне его: вода сюда только заливается), и номер водоёма конечного объёма (целое, 0 -
    ///   уровень постоянный, как у океана);
    /// - хук шейдера поверхности (Water/water-surface.srsl) с тем же уровнем, границей и номером водоёма.
    /// Водоём конечного объёма мелеет: вода, ушедшая из него в симуляцию, опускает его уровень по кривой объёма (WaterLakes).
    /// Вокруг наблюдателя блоки воды считаются запросами плотности (TerrainDensityQueries) и пересчитываются после правок.
    /// В блоке без правок вода стоит в пустых точках водоёма ниже уровня. В блоке с правками - в пустых точках, связанных
    /// пустыми точками с водой водоёма, ниже уровня этого водоёма (заливка), поэтому канава от берега заполняется на любом
    /// удалении, а яма в стороне сухая.
    /// С simulate правка плотности загруженного блока не заливает его сразу, а включает в нём симуляцию: вода течёт в
    /// выкопанное из водоёма (резервуар постоянного уровня), падает и растекается; затихший блок засыпает с её результатом.
    /// Тик симуляции идёт в рабочем потоке от конца Update до следующего: пока он идёт, блоки воды и симуляция не меняются.
    /// С meshMaterial воду блоков симуляции рисует их меш (WaterMeshBuilder), сетка колец в этих блоках отбрасывается.
    /// Меши изменившихся блоков строятся в том же потоке все по одному состоянию воды и подменяются в одном кадре; шейдер
    /// ведёт вершины от положения в прошлом меше к новому, пока не построены следующие.
    /// Поверхность - сетка колец вокруг наблюдателя, вершины ставит на уровень воды шейдер материала surfaceMaterial;
    /// где заливка разошлась с водоёмом, шейдер берёт её результат по столбцам блоков с правками (ShaderGlobals).
    /// Камера под водой - объём вокруг неё с материалом underwaterMaterial (Water/water-underwater.srsl).
    /// @category(World)
    class WaterSystem : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        SR_CLASS()
    public:
        ~WaterSystem() override;

        void Update(float_t dt) override;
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

    private:
        SR_NODISCARD Terrain* GetTerrain() const;
        SR_NODISCARD WaterBlock* FindMutableBlock(const SR_MATH_NS::IVector3& coord);

        void UpdateDensityChanges(Terrain& terrain);
        void CollectEditBlocks(const Terrain& terrain, const SR_MATH_NS::IVector3& center);
        SR_NODISCARD bool IsNearEditBlock(const SR_MATH_NS::IVector3& coord) const;
        void RequestBlocks(Terrain& terrain, const SR_MATH_NS::IVector3& center);
        bool RequestBlock(Terrain& terrain, const SR_MATH_NS::IVector3& coord);
        void ReleaseFarBlocks(const SR_MATH_NS::IVector3& center);
        /// Блок нужен блокам воды: загружен, рядом с наблюдателем, с правками или с симуляцией
        SR_NODISCARD bool IsBlockWanted(const SR_MATH_NS::IVector3& coord, const SR_MATH_NS::IVector3& center) const;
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
        void UpdateLakeShaderGlobals();
        /// Опускание уровня водоёма, применённое к блокам (м)
        SR_NODISCARD float_t GetLakeDrop(uint32_t id) const;

        void UpdateFlood(const Terrain& terrain);
        /// Загружены блоки с правками и все их соседи, через которые может прийти вода
        SR_NODISCARD bool IsFloodReady(const Terrain& terrain) const;
        SR_NODISCARD bool IsBlockAvailable(const Terrain& terrain, const SR_MATH_NS::IVector3& coord) const;
        /// Пустые точки блоков с правками, связанные с водой водоёма; блоки без правок не меняются
        void Flood(const Terrain& terrain);
        void AddFloodSeed(WaterBlock& block, int32_t index, float_t level, bool isSource);
        /// Заливка от семян одного уровня. Пустота, свободная и без правок, и вода ниже - стоки: вода утекла бы туда,
        /// поэтому в каждой точке стоит не выше уровня, на котором из неё можно дойти до стока
        void FloodLevel(float_t sourceLevel, float_t voxelHeight);
        SR_NODISCARD WaterBlock* FindNeighbourPoint(WaterBlock& block, int32_t index, const SR_MATH_NS::IVector3& direction, int32_t& neighbourIndex);
        /// Точка выше уровня, куда вода не идёт, - level; ниже - высота, до которой опускается уровень
        SR_NODISCARD float_t GetFloodOutlet(const WaterBlock& block, int32_t index, float_t level, float_t voxelHeight) const;
        bool FloodTo(WaterBlock& block, int32_t index, float_t level, float_t voxelHeight);

        /// true - пора тика симуляции
        SR_NODISCARD bool UpdateSimulation(Terrain& terrain, float_t dt);
        SR_NODISCARD float_t GetSimulationStep() const;
        /// Тик и (или) постройка мешей в рабочем потоке; без потоков - сразу
        void StartSimulationTick(bool isTick, bool isMeshes);
        SR_NODISCARD bool IsSimulationTickDone() const;
        void WaitSimulationTick() const;
        /// Ждёт тик, если он идёт, и применяет его результат: после этого блоки воды и симуляцию можно менять
        void FinishSimulationTick(Terrain& terrain);
        /// Работа рабочего потока: меши, затем тик
        void RunSimulationJob();
        /// Результат тика: вода изменившихся блоков, уснувшие и разбуженные блоки
        void ApplySimulationTick(const Terrain& terrain);
        bool SimulationWorkerStep();
        void StopSimulationWorker();
        /// Включает блок в симуляцию; уже активный только обновляет грунт и резервуары, его вода остаётся
        void ActivateSimulationBlock(WaterBlock& block);
        /// Вода блока из результата симуляции: заполненность, уровни, столбцы поверхности
        void ApplySimulationBlock(const Terrain& terrain, WaterBlock& block, const WaterSimulationBlock& simulationBlock);
        /// Клетка сетки вне симуляции для WaterSimulation: вода водоёма и неуснувшей заливки - резервуар
        bool GetSimulationBoundary(const SR_MATH_NS::IVector3& point, WaterSimulationBoundaryCell& cell) const;
        /// Масса воды точки блока в объёмах клетки, с давлением по её уровню
        SR_NODISCARD float_t GetPointMass(const WaterBlock& block, int32_t index) const;
        /// Сосед блока - в симуляции или с её результатом
        SR_NODISCARD bool IsNearSimulatedBlock(const SR_MATH_NS::IVector3& coord) const;

        /// Убирает ненужные меши; раз в WATER_MESH_REBUILD_INTERVAL - задания на меши изменившихся блоков и их соседей.
        /// true - задания есть
        SR_NODISCARD bool CollectMeshJobs(Terrain& terrain, float_t dt);
        SR_NODISCARD bool IsMeshNeeded(const WaterBlock* pBlock, const SR_MATH_NS::IVector3& center) const;
        /// В рабочем потоке: читает блоки воды
        void BuildMeshJobs();
        void ApplyMeshJobs(Terrain& terrain);
        /// Доля пути вершин от прошлого меша к новому - шейдеру
        void UpdateMeshBlend(float_t dt);
        void DestroyMeshes();

        void UpdateSurface(Terrain& terrain);
        void BuildSurfaceMesh(float_t radius);
        void UpdateShaderGlobals(const Terrain& terrain);
        /// Столбцы блоков с правками для шейдера поверхности: есть ли вода у поверхности водоёма
        void UpdateSurfaceBlocks(const Terrain& terrain, const SR_MATH_NS::IVector3& center);
        void BuildSurfaceColumns(const Terrain& terrain, WaterBlock& block) const;
        void DestroySurface();

        void UpdateUnderwater(Terrain& terrain);
        void BuildVolumeMesh();
        void DestroyVolume();

        SR_NODISCARD float_t GetLocalDepth(const Terrain& terrain, const SR_MATH_NS::FVector3& local) const;
        SR_NODISCARD float_t GetLocalFill(const Terrain& terrain, const SR_MATH_NS::FVector3& local) const;

        /// Точка сетки террейна, ближайшая к точке в координатах террейна
        SR_NODISCARD SR_MATH_NS::IVector3 GetNearestPoint(const Terrain& terrain, const SR_MATH_NS::FVector3& localPosition) const;
        SR_NODISCARD SR_MATH_NS::FVector3 GetPointPosition(const Terrain& terrain, const SR_MATH_NS::IVector3& point) const;
        SR_NODISCARD static SR_MATH_NS::IVector3 GetBlockOf(const SR_MATH_NS::IVector3& point);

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
        /// @property @tooltip(Материал толщи воды вокруг камеры под водой: шейдер на основе Engine/Shaders/Water/water-underwater.srsl)
        /// @customArgs(pick: enabled, filter name: Material, relative: resources)
        /// @customArg(filter value: mat)
        SR_UTILS_NS::Path m_underwaterMaterial;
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

        struct FloodPoint {
            WaterBlock* pBlock = nullptr;
            int32_t index = 0;
        };

        struct FloodSeed {
            WaterBlock* pBlock = nullptr;
            int32_t index = 0;
            float_t level = 0.f;
            /// вода водоёма без правок: стоит на своём уровне, даже если заливка от неё опустилась
            bool isSource = false;
        };

        struct SpillPoint {
            FloodPoint point;
            /// уровень, выше которого вода из точки утекает в сток
            float_t level = 0.f;
        };

        struct SurfaceBlockKey {
            SR_MATH_NS::IVector3 coord;
            uint64_t version = 0;
        };

        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, SR_UTILS_NS::RawPointerHolder<WaterBlock>> m_blocks;
        /// Блоки, плотность которых изменилась после расчёта; старые данные остаются до нового результата
        SR_UTILS_NS::Vector<DirtyBlock> m_dirtyBlocks;
        /// Блоки с правками плотности в радиусе заливки, по прошлому Update
        SR_HTYPES_NS::FlatHashSet<SR_MATH_NS::IVector3> m_editBlocks;
        /// Блок наблюдателя, для которого выбраны блоки шейдера поверхности (ближайшие)
        SR_MATH_NS::IVector3 m_surfaceBlocksCenter;
        SR_UTILS_NS::Vector<FloodPoint> m_floodQueue;
        SR_UTILS_NS::Vector<FloodSeed> m_floodSeeds;
        /// Уровни семян заливки с точностью WATER_LEVEL_TOLERANCE
        SR_UTILS_NS::Vector<float_t> m_floodLevels;
        SR_UTILS_NS::Vector<SpillPoint> m_spillHeap;
        uint16_t m_floodGroup = 0;
        /// Параметры плотности, отданные шейдеру поверхности через ShaderGlobals
        SR_UTILS_NS::Vector<TerrainDensityParameter> m_appliedParameters;
        TerrainDensityQueries m_queries;
        WaterSimulation m_simulation;
        WaterLakes m_lakes;
        /// Время с прошлого применения уровней водоёмов
        float_t m_lakeApplyTime = 0.f;
        /// Точки блока, переставшие быть водой водоёма при смене его уровня
        SR_UTILS_NS::Vector<int32_t> m_lostSources;
        /// Накопленное время до следующего тика симуляции
        float_t m_simulationTime = 0.f;
        WaterSimulation::BoundaryFunction m_simulationBoundary;
        SR_HTYPES_NS::Thread::Ptr m_pSimulationWorker = nullptr;
        mutable std::mutex m_simulationMutex;
        mutable std::condition_variable m_simulationCondition;
        /// Тик запущен и его результат ещё не применён
        bool m_isTickInFlight = false;
        /// Состав запущенной работы рабочего потока
        bool m_isTickPending = false;
        bool m_isMeshJobPending = false;
        /// Под m_simulationMutex
        bool m_isTickRequested = false;
        bool m_isTickDone = false;
        bool m_isStopSimulationWorker = false;
        uint64_t m_densityRevision = 0;
        uint64_t m_nextVersion = 0;
        bool m_isFloodDirty = false;
        bool m_isSurfaceBlocksDirty = true;
        /// Блоки, отданные шейдеру поверхности: одинаковый набор не загружается повторно
        SR_UTILS_NS::Vector<SurfaceBlockKey> m_surfaceBlocks;
        SR_UTILS_NS::Vector<const WaterBlock*> m_surfaceCandidates;
        /// Блоков для шейдера поверхности больше, чем он принимает (по прошлому UpdateSurfaceBlocks)
        bool m_isSurfaceOverflow = false;
        /// Высоты поверхности в неполных клетках блока симуляции (ApplySimulationBlock)
        SR_UTILS_NS::Vector<float_t> m_surfaceLevelSamples;

        SR_UTILS_NS::GameObject::Ptr m_surfaceObject;
        SR_HTYPES_NS::Ref<SR_GTYPES_NS::ProceduralMesh> m_surfaceMesh;
        /// Радиус сферы, под который построена сетка поверхности (0 - плоский мир)
        float_t m_surfaceMeshRadius = -1.f;
        uint32_t m_surfaceMeshRings = 0;
        uint32_t m_surfaceMeshSegments = 0;

        struct MeshEntry {
            SR_UTILS_NS::GameObject::Ptr object;
            SR_HTYPES_NS::Ref<SR_GTYPES_NS::ProceduralMesh> mesh;
            /// WaterBlock::version, по которой построен меш
            uint64_t version = 0;
            /// углы поверхности меша: по ним следующий меш находит прежние положения вершин
            SR_UTILS_NS::Vector<WaterMeshCorner> corners;
            /// вершины меша идут от прошлого положения: на следующей постройке ему нужны прошлые, равные новым
            bool isMoving = false;
        };

        struct MeshJob {
            SR_MATH_NS::IVector3 coord;
            WaterMeshBuilder::Settings settings;
            uint64_t version = 0;
            /// углы прошлого меша блока
            SR_UTILS_NS::Vector<WaterMeshCorner> previous;
            SR_UTILS_NS::Vector<WaterMeshCorner> corners;
            SR_UTILS_NS::VertexDataBuffer vertices;
            SR_UTILS_NS::Vector<uint32_t> indices;
            bool isMoving = false;
        };

        /// Меши воды блоков симуляции
        SR_HTYPES_NS::FlatHashMap<SR_MATH_NS::IVector3, MeshEntry> m_meshes;
        /// Задания рабочему потоку: первые m_meshJobsCount, остальные хранят память для следующих
        SR_UTILS_NS::Vector<MeshJob> m_meshJobs;
        uint32_t m_meshJobsCount = 0;
        SR_HTYPES_NS::FlatHashSet<SR_MATH_NS::IVector3> m_meshRebuild;
        SR_UTILS_NS::Vector<SR_MATH_NS::IVector3> m_meshChanged;
        /// Время с прошлого сбора заданий и с подмены мешей
        float_t m_meshJobTime = 0.f;
        float_t m_meshBlendTime = 1e6f;
        /// Используется только работой рабочего потока
        WaterMeshBuilder m_meshBuilder;

        SR_UTILS_NS::GameObject::Ptr m_volumeObject;
        SR_HTYPES_NS::Ref<SR_GTYPES_NS::ProceduralMesh> m_volumeMesh;
        bool m_isCameraUnderwater = false;
        bool m_isVolumeEnabled = false;

    };
}

#endif //SR_ENGINE_WORLD_WATER_SYSTEM_H

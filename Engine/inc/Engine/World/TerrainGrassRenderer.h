//
// Created by Monika on 27.09.2026.
//

#ifndef SR_ENGINE_WORLD_TERRAIN_GRASS_RENDERER_H
#define SR_ENGINE_WORLD_TERRAIN_GRASS_RENDERER_H

#include <Engine/stdInclude.h>
#include <Engine/World/TerrainGrassBatch.h>

#include <Graphics/Types/IRenderComponent.h>
#include <Graphics/Memory/SSBO.h>

#include <Utils/Math/Vector3.h>
#include <Utils/Math/Vector4.h>
#include <Utils/Math/AABB.h>

namespace SR_CORE_NS {
    /// Один инстанс травинки. Поворот, высота, ширина, изгиб и тип выводятся в вершинном шейдере из random.
    /// Шум по позиции считается при генерации: в шейдере он повторялся бы на каждой вершине травинки.
    struct TerrainGrassInstance {
        SR_MATH_NS::FVector3 position; /// корень травинки в мировых осях относительно позиции объекта чанка
        float_t rank = 0.f;            /// [0, 1), внутри ячейки инстансы отсортированы по нему (LOD плотности)
        SR_MATH_NS::FVector3 normal;   /// нормаль поверхности террейна в корне (мировая)
        float_t random = 0.f;          /// [0, 1), сид вариативности травинки
        /// UNorm8: два случайных значения кланпа, шум сухости, шум оттенка
        std::array<uint8_t, 4> variation = { };
    };

    /// Атрибут UNorm8 последний: VertexLayoutDescription выравнивает начало атрибута по 16 байт, но не шаг
    static_assert(sizeof(TerrainGrassInstance) == 36, "TerrainGrassInstance must be 36 bytes!");

    /// Детализация травинки: ступени с разным числом сегментов (ближняя, средняя, дальняя)
    static constexpr uint32_t SR_TERRAIN_GRASS_SEGMENT_TIERS = 3;
    static constexpr uint32_t SR_TERRAIN_GRASS_MAX_SEGMENTS = 7;
    /// Индексы ступени сдвинуты на номер ступени * это значение: по VERTEX_INDEX шейдер узнаёт число сегментов draw call'а.
    /// Не меньше числа вершин травинки при SR_TERRAIN_GRASS_MAX_SEGMENTS (3 * 7 + 1) и пучка (static_assert ниже)
    static constexpr uint32_t SR_TERRAIN_GRASS_TIER_VERTEX_BASE = 64;

    /// Пучок травы - пересекающиеся квады: 3 ряда (средний для изгиба по высоте) по 3 вершины.
    /// Плоский квад использует только крайние столбцы, изогнутый - и средний (дуга поперёк квада).
    /// Ступени детализации - префиксы одного буфера индексов с разным числом квадов
    static constexpr uint32_t SR_TERRAIN_GRASS_MAX_CARD_QUADS = 4;
    static constexpr uint32_t SR_TERRAIN_GRASS_CARD_QUAD_VERTICES = 9;
    static constexpr uint32_t SR_TERRAIN_GRASS_CARD_QUAD_INDICES = 12;
    static constexpr uint32_t SR_TERRAIN_GRASS_CURVED_CARD_QUAD_INDICES = 24;
    static_assert(SR_TERRAIN_GRASS_MAX_CARD_QUADS * SR_TERRAIN_GRASS_CARD_QUAD_VERTICES <= SR_TERRAIN_GRASS_TIER_VERTEX_BASE);

    /// Blades - каждая травинка строится геометрией. Cards - инстанс является пучком из текстурированных квадов:
    /// при той же густоте поля инстансов и вершин в разы меньше
    SR_ENUM_NS_CLASS_T(TerrainGrassRenderMode, uint8_t,
        Blades,
        Cards
    )

    /// Количество корзин по rank. Позволяет рисовать префикс ячейки, отбрасывая "лишние" травинки вдали.
    static constexpr uint32_t SR_TERRAIN_GRASS_RANK_BUCKETS = 32;
    /// Шаг квантования LOD-уровня (в корзинах). Чем больше, тем реже пересобираются командные буферы.
    static constexpr uint32_t SR_TERRAIN_GRASS_LOD_STEP = 4;

    /// Ячейка травы (колонка в плоскости XZ). Инстансы ячейки лежат в буфере непрерывно
    /// и отсортированы по корзинам rank, поэтому любой LOD ячейки - это один непрерывный диапазон.
    struct TerrainGrassCell {
        SR_MATH_NS::AABB bounds; /// мировые границы (для выбора LOD и отсечения)
        uint32_t start = 0;      /// первый инстанс ячейки в буфере
        /// cumulative[i] - число инстансов ячейки с rank < (i + 1) / SR_TERRAIN_GRASS_RANK_BUCKETS
        std::array<uint32_t, SR_TERRAIN_GRASS_RANK_BUCKETS> cumulative = { };
    };

    /// Параметры дистанционного LOD. Одни и те же значения используются на CPU (сколько инстансов рисовать)
    /// и в шейдере (плавное исчезновение отдельных травинок), поэтому задаются в одном месте - в TerrainGrass.
    struct TerrainGrassLodParams {
        float_t fullDensityDistance = 12.f; /// до этой дистанции рисуется 100% травинок
        float_t maxDistance = 80.f;         /// после неё травы нет
        float_t falloff = 1.6f;             /// степень кривой убывания плотности
        float_t minKeep = 0.04f;            /// минимальная доля травинок перед полным исчезновением
        float_t segmentsLodDistance = 25.f; /// после этой дистанции травинка строится из lowSegments сегментов
        float_t farSegmentsLodDistance = 60.f; /// после этой дистанции - из farSegments сегментов (0 - без дальней ступени)
        uint32_t segments = 5;              /// сегментов у ближней травинки (1..7)
        uint32_t lowSegments = 2;           /// сегментов у средней травинки (1..segments)
        uint32_t farSegments = 1;           /// сегментов у дальней травинки (1..lowSegments)
        uint32_t cardQuads = 3;             /// квадов у ближнего пучка (1..SR_TERRAIN_GRASS_MAX_CARD_QUADS)
        uint32_t lowCardQuads = 2;          /// квадов у среднего пучка (1..cardQuads)
        uint32_t farCardQuads = 1;          /// квадов у дальнего пучка (1..lowCardQuads), один квад разворачивается к камере
        bool curvedCards = false;           /// квады пучка изогнуты дугой и наклонены (вдвое больше треугольников)
        /// Доля рисуемых травинок поверх дистанционного LOD. Только при отрисовке (префикс по rank):
        /// генерация не зависит от неё, поэтому смена не требует перегенерации
        float_t densityScale = 1.f;

        /// Доля травинок на дистанции без densityScale - столько генерируется
        SR_NODISCARD float_t GetKeepFraction(float_t distance) const noexcept;
        /// Доля рисуемых травинок на дистанции
        SR_NODISCARD float_t GetDrawKeepFraction(float_t distance) const noexcept { return GetKeepFraction(distance) * densityScale; }
        /// Ступень детализации ячейки на дистанции (0 - ближняя)
        SR_NODISCARD uint32_t GetSegmentsTier(float_t distance) const noexcept;
        SR_NODISCARD uint32_t GetTierSegments(uint32_t tier) const noexcept;
        SR_NODISCARD uint32_t GetTierCardQuads(uint32_t tier) const noexcept;
        SR_NODISCARD bool operator==(const TerrainGrassLodParams& other) const noexcept = default;
    };

    /// Конус видимости камеры для отсечения ячеек травы. Конус описывает фрустум целиком
    /// (по диагонали экрана) с запасом, поэтому отсечение консервативное: лучше нарисовать лишнюю
    /// ячейку, чем потерять видимую. Запас позволяет не пересчитывать отсечение на каждый поворот камеры.
    struct TerrainGrassCullCone {
        SR_MATH_NS::FVector3 position;
        SR_MATH_NS::FVector3 direction;
        float_t halfAngle = 0.f; /// радианы

        SR_NODISCARD bool IsVisible(const SR_MATH_NS::AABB& bounds) const noexcept;
    };

    /// Максимум одновременно учитываемых приминающих точек (объекты + точки их следов).
    static constexpr uint32_t SR_TERRAIN_GRASS_MAX_BENDERS = 256;

    /// Одна приминающая точка. Раскладка совпадает с SSBO "grassBenders" в шейдере (std430, 32 байта).
    struct TerrainGrassBenderGPU {
        SR_MATH_NS::FVector3 position;
        float_t radius = 0.f;
        SR_MATH_NS::FVector3 direction; /// направление движения в плоскости XZ (нулевое - трава расходится от центра)
        float_t strength = 0.f;
    };

    static_assert(sizeof(TerrainGrassBenderGPU) == 32, "TerrainGrassBenderGPU must be 32 bytes!");

    /// Общий для всех чанков набор приминающих точек. Хранит свой SSBO на каждый кадр в полёте:
    /// командные буферы кешируются, поэтому писать в буфер кадра, который ещё читает GPU, нельзя.
    /// @noCopyable
    class TerrainGrassBenders final : public SR_HTYPES_NS::RefObject<TerrainGrassBenders> {
        using Super = SR_HTYPES_NS::RefObject<TerrainGrassBenders>;
    public:
        using Ptr = SR_HTYPES_NS::Ref<TerrainGrassBenders>;

    public:
        TerrainGrassBenders();

    public:
        /// Поток сцены.
        void SetBenders(const SR_UTILS_NS::Vector<TerrainGrassBenderGPU>& benders);

        /// Поток рендера. Заливает актуальные данные в SSBO текущего кадра и возвращает его.
        SR_NODISCARD int32_t PrepareFrame(SR_GRAPH_NS::Pipeline* pPipeline, uint32_t& count);
        /// Поток рендера. Сфера (xyz - центр, w - радиус), в которую попадают все точки вместе с их радиусами.
        SR_NODISCARD SR_MATH_NS::FVector4 GetBounds();

        void FreeVideoMemory();

    private:
        std::mutex m_mutex;
        std::array<TerrainGrassBenderGPU, SR_TERRAIN_GRASS_MAX_BENDERS> m_data = { };
        uint32_t m_count = 0;
        uint64_t m_version = 0;
        SR_MATH_NS::FVector4 m_bounds;

        std::array<SR_GRAPH_NS::SSBOInstance::Ptr, SR_MAX_FRAMES_IN_FLIGHT> m_SSBOs;
        std::array<uint64_t, SR_MAX_FRAMES_IN_FLIGHT> m_uploadedVersions = { };

    };

    /// Рендерер травы одного чанка террейна. Добавляется на объект чанка системой TerrainGrass автоматически.
    /// Вершинного буфера нет: травинка строится в шейдере по VERTEX_INDEX (индексы - своя сетка на ступень детализации).
    /// Инстансы лежат участком в общем буфере TerrainGrassBatch и перезаливаются только при перегенерации травы чанка;
    /// рисует всю траву ведущий рендерер. Командные буферы пересобираются только когда меняется LOD-уровень
    /// или видимость какой-либо ячейки.
    /// @noCopyable @category(Render)
    class TerrainGrassRenderer : public SR_GTYPES_NS::IRenderComponent {
        SR_CLASS()
        using Super = SR_GTYPES_NS::IRenderComponent;
        friend class TerrainGrassBatch;
    public:
        /// Поток сцены. Данные будут залиты на GPU при ближайшей сборке командного буфера.
        void SetInstances(SR_UTILS_NS::Vector<TerrainGrassInstance>&& instances, SR_UTILS_NS::Vector<TerrainGrassCell>&& cells);
        void ClearInstances();

        /// Поток сцены. Пересчитывает LOD и видимость ячеек. Возвращает true, если набор отрисовки изменился.
        /// pCone == nullptr отключает отсечение.
        bool UpdateLod(const SR_MATH_NS::FVector3& observer, const TerrainGrassLodParams& params, const TerrainGrassCullCone* pCone);

        /// Поток сцены. Общий набор приминающих точек.
        void SetBenders(const TerrainGrassBenders::Ptr& pBenders);
        /// Поток сцены. Общий буфер инстансов, в который рендерер заливает свою траву
        void SetBatch(const TerrainGrassBatch::Ptr& pBatch);
        /// Поток сцены. Направление "вверх" поверхности чанка (для сферических миров не совпадает с Y)
        void SetUpDirection(const SR_MATH_NS::FVector3& up);
        /// Поток сцены. Не рисоваться, оставаясь готовым: место чанка ещё закрывает заменяемый чанк со своей травой
        void SetSuppressed(bool suppressed);
        /// Поток сцены. Материал режима выставляет TerrainGrass: шейдеры травинок и пучков строят разную геометрию
        void SetRenderMode(TerrainGrassRenderMode mode);
        SR_NODISCARD TerrainGrassRenderMode GetRenderMode() const noexcept { return m_renderMode; }
        /// Поток сцены. Траву всех чанков рисует ведущий, поэтому в очередях рендера состоит только он
        void SetLeader(bool isLeader);

        SR_NODISCARD uint32_t GetInstancesCount() const noexcept { return m_instancesCount; }
        SR_NODISCARD uint32_t GetDrawnInstancesCount() const noexcept { return m_drawnCount; }
        SR_NODISCARD bool HasInstances() const noexcept { return m_instancesCount > 0; }

        void OnEnable() override;
        void OnDisable() override;
        void OnDestroy() override;
        void OnMatrixDirty() override;
        void FreeVideoMemory() override;
        bool Bind() override;
        void Draw() override;

        /// Сигнатура базового класса. Нужен DrawRenderObject для выбора индексированной отрисовки
        SR_NODISCARD SR_UTILS_NS::Optional<int32_t> GetIBO() const override;

        SR_NODISCARD bool ExecuteInEditMode() const override { return true; }

        void UseMaterial(SR_GTYPES_NS::Shader& shader) override;
        void UseModelMatrix(SR_GTYPES_NS::Shader& shader) override;
        void UseSSBO() override;

        /// Раньше террейна: его пиксель дороже, и закрытую травой землю отбрасывает тест глубины
        SR_NODISCARD int64_t GetRenderPriority() const noexcept override { return -1; }

        SR_NODISCARD int32_t GetVirtualUBO() const override { return m_virtualUBO; }
        /// Отсечение выполняется самим рендерером по ячейкам (см. UpdateLod), AABB объекта чанка для травы не подходит.
        SR_NODISCARD SR_GRAPH_NS::FrustumCullingType GetFrustumCullingType() const noexcept override { return SR_GRAPH_NS::FrustumCullingType::None; }

        SR_NODISCARD SR_UTILS_NS::VertexLayoutDescriptionsRef GetShaderVertexLayoutDescriptions() const noexcept override;

    protected:
        SR_NODISCARD bool IsRegistrationAllowed() const noexcept override { return m_isLeader; }

    private:
        struct DrawRange {
            uint32_t start = 0;
            uint32_t count = 0;
            uint32_t tier = 0;
            /// ближайшая из склеенных ячеек: диапазоны рисуются от ближних к дальним (раньше срабатывает early-Z)
            float_t distance = 0.f;
        };

        /// Индексы ступеней не зависят от настроек и создаются один раз. Только поток рендера.
        bool EnsureIBOs(SR_GRAPH_NS::Pipeline* pPipeline);
        bool EnsureCardIBOs(SR_GRAPH_NS::Pipeline* pPipeline);
        /// Под m_mutex.
        void RebuildRanges();
        void MarkRenderDirty();
        /// Изменился набор вызовов: вместе с командными буферами пересобираются команды TerrainGrassBatch
        void MarkCommandsDirty();

    private:
        mutable std::mutex m_mutex;

        /// Копия на CPU живёт и после заливки: при росте общего буфера трава переливается в новый
        SR_UTILS_NS::Vector<TerrainGrassInstance> m_pendingInstances;
        SR_UTILS_NS::Vector<TerrainGrassCell> m_cells;
        /// Упакованный уровень ячейки: биты 0..5 - число корзин rank, биты 6..7 - ступень детализации травинки.
        SR_UTILS_NS::Vector<uint8_t> m_cellLevels;
        /// Дистанции ячеек с последнего UpdateLod - для порядка отрисовки
        SR_UTILS_NS::Vector<float_t> m_cellDistances;
        SR_UTILS_NS::Vector<DrawRange> m_ranges;
        TerrainGrassLodParams m_lodParams;
        TerrainGrassBenders::Ptr m_pBenders;
        TerrainGrassBatch::Ptr m_pBatch;
        SR_MATH_NS::FVector3 m_up = SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
        bool m_isDataDirty = false;
        bool m_isLeader = false;

        std::atomic<uint32_t> m_instancesCount = 0;
        std::atomic<uint32_t> m_drawnCount = 0;
        std::atomic<bool> m_isSuppressed = false;
        std::atomic<TerrainGrassRenderMode> m_renderMode = TerrainGrassRenderMode::Blades;

        /// Участок в общем буфере TerrainGrassBatch, под m_mutex
        uint32_t m_uploadedCount = 0;
        uint32_t m_regionStart = 0;
        uint32_t m_regionCount = 0;

        std::array<int32_t, SR_TERRAIN_GRASS_SEGMENT_TIERS> m_IBOs = { SR_ID_INVALID, SR_ID_INVALID, SR_ID_INVALID };
        std::array<int32_t, SR_TERRAIN_GRASS_SEGMENT_TIERS> m_cardIBOs = { SR_ID_INVALID, SR_ID_INVALID, SR_ID_INVALID };
        std::array<int32_t, SR_TERRAIN_GRASS_SEGMENT_TIERS> m_curvedCardIBOs = { SR_ID_INVALID, SR_ID_INVALID, SR_ID_INVALID };
        int32_t m_virtualUBO = SR_ID_INVALID;
        int32_t m_virtualDescriptor = SR_ID_INVALID;

    };
}

#endif //SR_ENGINE_WORLD_TERRAIN_GRASS_RENDERER_H

//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAVIGATION_SYSTEM_H
#define SR_ENGINE_NAVIGATION_NAVIGATION_SYSTEM_H

#include <Engine/Navigation/NavAgent.h>
#include <Engine/Navigation/NavigationBuildWorker.h>

#include <Navigation/NavAvoidance.h>
#include <Navigation/NavigationRegion.h>
#include <Navigation/NavigationSettings.h>

#include <Utils/ECS/Component.h>
#include <Utils/FileSystem/PathDataAccessor.h>
#include <Utils/Types/FlatHashMap.h>

namespace SR_CORE_NS {
    class Terrain;
    class NavModifierVolume;

    /// Навигационная сетка вокруг наблюдателя, строится в игре тайлами и перестраивается по месту изменений.
    /// Геометрия - поверхность LOD0 террейна на том же объекте (если он есть) и статические CollisionShape сцены,
    /// области - NavModifierVolume, связи - NavLink.
    /// С террейном координаты сетки - координаты террейна (сдвиг FloatingOrigin их не меняет), без него - мировые
    /// со сдвигом якоря. Наблюдатель - как у Terrain::GetObserver.
    /// Тайл ждёт, пока чанки LOD0 в нём загружены; старая сетка тайла остаётся до готовности новой.
    /// На сфере плоскость тайлов касается поверхности в якоре. Когда «вверх» наблюдателя отклоняется от «вверх» якоря на
    /// reanchorAngle, рядом строится регион с якорем у наблюдателя; запросы идут в старый, пока новый не соберёт все тайлы,
    /// которые может собрать.
    /// Без запуска сцены строится только с editorPreview.
    /// @category(World)
    class NavigationSystem : public SR_UTILS_NS::Component {
        using Super = SR_UTILS_NS::Component;
        SR_CLASS()
    public:
        ~NavigationSystem() override;

        void Update(float_t dt) override;
        void OnEnable() override;
        void OnDisable() override;
        void OnDestroy() override;
        void OnOriginShifted(const SR_MATH_NS::FVector3& delta) override;

        SR_NODISCARD bool ExecuteInEditMode() const override { return true; }

        /// Первая включённая система сцены
        SR_NODISCARD static NavigationSystem* Find(const SR_WORLD_NS::Scene* pScene);

        SR_NODISCARD bool IsReady() const noexcept { return m_pActive != nullptr; }
        /// SR_ID_INVALID - типа агента нет
        SR_NODISCARD int32_t FindAgentType(SR_UTILS_NS::StringAtom name) const;
        /// Регион, который отвечает на запросы; только при IsReady
        SR_NODISCARD const SR_NAVIGATION_NS::NavigationRegion& GetRegion() const noexcept { return m_pActive->region; }

        bool FindPath(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to,
            const SR_NAVIGATION_NS::NavQueryFilter& filter, SR_NAVIGATION_NS::NavPath& path) const;
        SR_NODISCARD bool FindNearestPoint(uint32_t agentType, const SR_MATH_NS::FVector3& point, const SR_NAVIGATION_NS::NavQueryFilter& filter,
            SR_MATH_NS::FVector3& result) const;
        SR_NODISCARD bool Raycast(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to,
            const SR_NAVIGATION_NS::NavQueryFilter& filter, SR_NAVIGATION_NS::NavRaycastHit& hit) const;
        SR_NODISCARD bool FindRandomPoint(uint32_t agentType, const SR_MATH_NS::FVector3& center, float_t radius,
            const SR_NAVIGATION_NS::NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const;

        /// Длина пути между мировыми точками, частичного - до ближайшей к цели точки; -1 - пути нет
        /// @method
        SR_NODISCARD float_t GetPathLength(int32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to) const;
        /// Путь доходит до цели
        /// @method
        SR_NODISCARD bool IsPathComplete(int32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to) const;

        /// Тайлы, задевающие мировые границы, перестраиваются
        void MarkWorldDirty(const SR_MATH_NS::AABB& worldBounds);
        void ReleaseAgent(NavAgent& agent);

        /// «Вверх» поверхности в мировой точке: у террейна - его GetUpDirection, без него - ось Y региона
        /// @method @evaluate
        SR_NODISCARD SR_MATH_NS::FVector3 GetUpDirection(const SR_MATH_NS::FVector3& position) const;

        /// Тайл под мировой точкой собран и не ждёт перестройки
        SR_NODISCARD bool IsTileReadyAt(uint32_t agentType, const SR_MATH_NS::FVector3& position) const;
        SR_NODISCARD uint32_t GetTileCount(uint32_t agentType) const;
        SR_NODISCARD uint32_t GetDirtyTileCount(uint32_t agentType) const;
        SR_NODISCARD uint32_t GetPendingBuildCount() const { return m_worker.GetPendingCount(); }
        SR_NODISCARD float_t GetLastBuildTimeMs() const noexcept { return m_lastBuildTimeMs; }
        SR_NODISCARD float_t GetMaxBuildTimeMs() const noexcept { return m_maxBuildTimeMs; }

    private:
        struct TileInfo {
            int32_t tileX = 0;
            int32_t tileZ = 0;
            float_t distance = 0.f;
            double_t lastBuildTime = -1.0;
            double_t retryTime = 0.0;
            uint32_t failures = 0;
            uint64_t lastAttemptFrame = 0;
            SR_UTILS_NS::Vector<uint64_t> debugLines;
            bool isInFlight = false;
            bool isBuilt = false;
            bool isWanted = false;
            bool isWaitingTerrain = false;
            bool isDebugDirty = false;
        };

        using TileMap = SR_HTYPES_NS::FlatHashMap<uint64_t, TileInfo>;

        struct RegionState : public SR_UTILS_NS::NonCopyable {
            SR_NAVIGATION_NS::NavigationRegion region;
            SR_UTILS_NS::Vector<TileMap> tiles;
            /// Якорь в координатах террейна; без террейна мировой якорь хранит сам регион
            SR_MATH_NS::FVector3 anchorTerrain;
            SR_MATH_NS::FVector3 up = SR_MATH_NS::FVector3(0.f, 1.f, 0.f);
            SR_MATH_NS::Quaternion inverseRotation = SR_MATH_NS::Quaternion::Identity();
            SR_MATH_NS::FVector3 observer;
            SR_MATH_NS::FVector3 debugAnchor;
            uint64_t generation = 0;
            /// Слотов тайлов в сетке каждого типа агента
            uint32_t maxTiles = 0;
            float_t bandCenter = 0.f;
            bool isBandValid = false;
            bool isOverflowWarned = false;
        };

        SR_NODISCARD bool IsWorking() const;
        bool Init();
        void Shutdown();
        RegionState* CreateRegion(const SR_MATH_NS::FVector3& anchorTerrain);
        void DestroyRegion(RegionState*& pState);

        SR_NODISCARD Terrain* GetTerrain() const;
        SR_NODISCARD SR_MATH_NS::FVector3 GetObserverLocal(const RegionState& state) const;
        void UpdateReanchor();
        SR_NODISCARD static bool IsRegionCovered(const RegionState& state);
        void UpdateAnchor(RegionState& state);
        void UpdateBand(RegionState& state);

        void CollectChanges();
        void MarkDirty(RegionState& state, const SR_MATH_NS::AABB& localBounds);
        static void MarkAllDirty(RegionState& state);
        void ApplyResults();
        void UpdateTiles(RegionState& state);
        void ScheduleBuilds();
        TileInfo* FindBuildCandidate(RegionState& state, uint32_t& agentType);
        bool CollectTileInput(RegionState& state, uint32_t agentType, int32_t tileX, int32_t tileZ, SR_NAVIGATION_NS::NavTileInput& input);
        void UpdateAgents(float_t dt);
        void UpdateDebug();
        void DrawTileDebug(uint32_t agentType, TileInfo& tile);
        static void RemoveTileDebug(TileInfo& tile);
        void UpdateStatistics();

        /// NavModifierVolume и NavLink: границы изменились - старые и новые тайлы перестраиваются; закрытие объёмов
        void CollectSourceChanges();
        void MarkSourceBounds(const SR_MATH_NS::AABB& bounds, SR_MATH_NS::AABB& appliedBounds, bool& hasAppliedBounds);
        /// false - типа области объёма нет или объём пустой
        bool GetLocalVolume(const RegionState& state, const NavModifierVolume& volume, SR_NAVIGATION_NS::NavConvexVolume& result);
        /// Перестроенный тайл снова открыт: закрытые объёмы закрываются в нём заново
        void ApplyClosedVolumes(RegionState& state, uint32_t agentType, int32_t tileX, int32_t tileZ);
        SR_NODISCARD int32_t FindAreaType(const SR_NAVIGATION_NS::NavigationRegion& region, SR_UTILS_NS::StringAtom name);

        SR_NODISCARD SR_MATH_NS::AABB GetTileBounds(const RegionState& state, uint32_t agentType, int32_t tileX, int32_t tileZ) const;
        /// rotation * (corner - origin) + translation по восьми углам
        SR_NODISCARD static SR_MATH_NS::AABB TransformBounds(const SR_MATH_NS::AABB& bounds, const SR_MATH_NS::FVector3& origin,
            const SR_MATH_NS::Quaternion& rotation, const SR_MATH_NS::FVector3& translation);
        SR_NODISCARD static uint64_t GetTileKey(int32_t tileX, int32_t tileZ) noexcept;

        void Register();
        void Unregister();

    private:
        /// @property
        SR_UTILS_NS::Path m_settingsPath = "Engine/Configs/Navigation.sras";
        /// @property @range(8.f, 2048.f) @tooltip(Тайлы строятся в этом радиусе вокруг наблюдателя, м. Больше зоны LOD0 террейна - бессмысленно: там нет его поверхности)
        float_t m_radius = 64.f;
        /// @property @range(0.f, 512.f) @tooltip(Без террейна тайлы строятся и в этом радиусе вокруг агентов этого процесса, м)
        float_t m_agentRadius = 24.f;
        /// @property @range(4.f, 1024.f) @tooltip(Высота области тайлов вверх и вниз от наблюдателя, м)
        float_t m_verticalRange = 48.f;
        /// @property @range(0.f, 512.f) @tooltip(Тайл выгружается дальше radius + unloadMargin)
        float_t m_unloadMargin = 16.f;
        /// @property @range(1, 32) @tooltip(Тайлов в сборке одновременно)
        uint32_t m_maxBuildsInFlight = 2;
        /// @property @range(0.f, 16.f) @tooltip(Бюджет снимка геометрии тайлов за кадр, мс; хотя бы один тайл за кадр)
        float_t m_snapshotBudgetMs = 2.f;
        /// @property @range(1, 64) @tooltip(Собранных тайлов, добавляемых в сетку за кадр)
        uint32_t m_maxTileAddsPerFrame = 4;
        /// @property @range(0.f, 10.f) @tooltip(Тайл перестраивается не чаще, с)
        float_t m_minRebuildInterval = 0.25f;
        /// @property @range(16, 65536) @tooltip(Итераций поиска путей агентов за кадр на все типы агентов)
        uint32_t m_pathIterationsPerFrame = 4096;
        /// @property @range(0.5f, 30.f) @tooltip(Сфера: угол между «вверх» наблюдателя и якоря сетки, после которого сетка строится заново с якорем у наблюдателя, градусы)
        float_t m_reanchorAngle = 2.f;
        /// @property @tooltip(Строить сетку в редакторе без запуска сцены)
        bool m_editorPreview = false;
        /// @property @tooltip(Рисовать рёбра полигонов: красные - край сетки, зелёные - внутренние)
        bool m_debugDraw = false;
        /// @property @tooltip(Тип агента, чья сетка рисуется)
        uint32_t m_debugAgentType = 0;

        /// @property @readOnly @dontSave
        uint32_t m_tilesCount = 0;
        /// @property @readOnly @dontSave
        uint32_t m_dirtyTilesCount = 0;
        /// @property @readOnly @dontSave
        uint32_t m_pendingBuildsCount = 0;
        /// @property @readOnly @dontSave
        float_t m_lastBuildTimeMs = 0.f;
        /// @property @readOnly @dontSave
        float_t m_maxBuildTimeMs = 0.f;
        /// @property @readOnly @dontSave
        uint32_t m_reanchorsCount = 0;
        /// @property @readOnly @dontSave
        bool m_isReanchoring = false;
        /// @property @readOnly @dontSave
        uint32_t m_agentsCount = 0;

    private:
        SR_NAVIGATION_NS::NavigationSettings::Ptr m_pSettings;
        RegionState* m_pActive = nullptr;
        /// Регион с новым якорем, строится рядом с активным
        RegionState* m_pPending = nullptr;
        NavigationBuildWorker m_worker;
        SR_UTILS_NS::Vector<NavigationBuildResult> m_results;
        SR_UTILS_NS::Vector<SR_MATH_NS::FVector3> m_scratchVertices;
        SR_UTILS_NS::Vector<int32_t> m_scratchIndices;
        SR_UTILS_NS::Vector<uint64_t> m_scratchKeys;
        SR_NAVIGATION_NS::NavAvoidance m_avoidance;
        SR_UTILS_NS::Vector<NavAgent*> m_scratchAgents;
        SR_UTILS_NS::Vector<NavAgent::NeighborInfo> m_neighbors;
        /// Мировые позиции CharacterController прошлого кадра - для их скорости
        SR_HTYPES_NS::FlatHashMap<const void*, SR_MATH_NS::FVector3> m_controllerPositions;
        SR_HTYPES_NS::FlatHashMap<const void*, SR_MATH_NS::FVector3> m_scratchControllerPositions;
        /// Типы областей, о которых уже предупредили
        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> m_unknownAreas;
        struct ObserverInfo {
            /// координаты региона
            SR_MATH_NS::FVector3 position;
            float_t radius = 0.f;
        };
        SR_UTILS_NS::Vector<ObserverInfo> m_observers;
        bool m_isAvoidanceReady = false;
        bool m_isActiveTurn = false;
        mutable bool m_isDuplicateWarned = false;

        SR_WORLD_NS::Scene* m_pRegisteredScene = nullptr;
        uint64_t m_terrainRevision = 0;
        uint64_t m_staticRevision = 0;
        double_t m_time = 0.0;
        uint64_t m_frame = 0;
        bool m_hasTerrain = false;
        bool m_isSphere = false;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAVIGATION_SYSTEM_H

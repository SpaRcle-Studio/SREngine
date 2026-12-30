//
// Created by Monika on 24.12.2026.
//

#ifndef SR_ENGINE_NAVIGATION_NAVIGATION_REGION_H
#define SR_ENGINE_NAVIGATION_NAVIGATION_REGION_H

#include <Navigation/NavLayer.h>
#include <Navigation/NavTileBuilder.h>

#include <Utils/Types/FlatHashMap.h>

namespace SR_NAVIGATION_NS {
    /// Область навигации со своим якорем: внутри неё всё в локальных координатах якоря (Y - его «вверх»), у каждого типа агента
    /// свой слой (INavLayer) по виду передвижения; у типа без бэкенда слоя нет, тайлы и запросы для него не работают.
    /// Запросы принимают и возвращают точки в пространстве якоря (мир или террейн).
    /// Тайл получает ревизию при каждой пометке грязным; результат сборки старой ревизии применяется, но тайл остаётся грязным.
    /// Тайлы и запросы - только из одного потока; сборка тайла (NavTileBuilder) - в любом
    class SR_NAVIGATION_DLL_API NavigationRegion final : public SR_UTILS_NS::NonCopyable {
    public:
        ~NavigationRegion() override;

    public:
        /// Типы - как в NavigationSettings: индекс типа агента и области в запросах - индекс в этих списках
        bool Init(const SR_UTILS_NS::Vector<NavAgentTypeInfo>& agentTypes, const SR_UTILS_NS::Vector<NavAreaTypeInfo>& areaTypes,
            const SR_MATH_NS::FVector3& anchorPosition, const SR_MATH_NS::Quaternion& anchorRotation, uint32_t maxTiles = 1024);
        void Clear();

        SR_NODISCARD bool IsValid() const noexcept { return !m_agents.empty(); }
        SR_NODISCARD uint32_t GetAgentTypeCount() const noexcept { return static_cast<uint32_t>(m_agents.size()); }
        /// SR_ID_INVALID - типа нет
        SR_NODISCARD int32_t FindAgentType(SR_UTILS_NS::StringAtom name) const;
        SR_NODISCARD const NavAgentTypeInfo& GetAgentType(uint32_t agentType) const;
        /// SR_ID_INVALID - типа нет
        SR_NODISCARD int32_t FindAreaType(SR_UTILS_NS::StringAtom name) const;
        /// Тип области поверхности вне объёмов: первый проходимый
        SR_NODISCARD uint8_t GetDefaultArea() const noexcept { return m_defaultArea; }
        /// Слой в локальных координатах региона (ToLocal); nullptr - у вида передвижения типа нет бэкенда
        SR_NODISCARD const INavLayer* GetLayer(uint32_t agentType) const;
        SR_NODISCARD INavLayer* GetLayer(uint32_t agentType);

        SR_NODISCARD const SR_MATH_NS::FVector3& GetAnchorPosition() const noexcept { return m_anchorPosition; }
        SR_NODISCARD const SR_MATH_NS::Quaternion& GetAnchorRotation() const noexcept { return m_anchorRotation; }
        /// Сдвиг пространства якоря (начало координат мира): данные тайлов локальные и не перестраиваются
        void SetAnchorPosition(const SR_MATH_NS::FVector3& position) noexcept { m_anchorPosition = position; }

        SR_NODISCARD SR_MATH_NS::FVector3 ToLocal(const SR_MATH_NS::FVector3& position) const;
        SR_NODISCARD SR_MATH_NS::FVector3 ToWorld(const SR_MATH_NS::FVector3& localPosition) const;
        SR_NODISCARD SR_MATH_NS::FVector3 ToWorldDirection(const SR_MATH_NS::FVector3& localDirection) const;

        void GetTileCoord(uint32_t agentType, const SR_MATH_NS::FVector3& position, int32_t& tileX, int32_t& tileZ) const;
        /// Конфигурация сборки; вход сборки - в локальных координатах (ToLocal)
        SR_NODISCARD NavTileBuildConfig GetBuildConfig(uint32_t agentType, int32_t tileX, int32_t tileZ) const;

        /// Новая ревизия тайла, её передают в ApplyTile вместе с результатом сборки
        uint64_t MarkTileDirty(uint32_t agentType, int32_t tileX, int32_t tileZ);
        SR_NODISCARD bool IsTileDirty(uint32_t agentType, int32_t tileX, int32_t tileZ) const;
        /// Ревизия, с которой начинают сборку: результат с ней делает тайл чистым, если тайл не пометили снова
        SR_NODISCARD uint64_t GetTileRevision(uint32_t agentType, int32_t tileX, int32_t tileZ) const;
        /// false - пока шла сборка, тайл снова пометили грязным (или пришёл результат старше применённого)
        bool ApplyTile(uint32_t agentType, int32_t tileX, int32_t tileZ, uint64_t revision, NavTileData&& data);
        void RemoveTile(uint32_t agentType, int32_t tileX, int32_t tileZ);

        /// NavMesh::SetVolumePassable во всех сетках; закрытие не переживает перестройку тайла - его повторяют для
        /// применённого тайла
        uint32_t SetVolumePassable(const NavConvexVolume& volume, bool isPassable);
        uint32_t SetVolumePassable(uint32_t agentType, const NavConvexVolume& volume, bool isPassable, int32_t tileX, int32_t tileZ);

        bool FindPath(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavPath& path) const;
        SR_NODISCARD bool FindNearestPoint(uint32_t agentType, const SR_MATH_NS::FVector3& point, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const;
        SR_NODISCARD bool Raycast(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavRaycastHit& hit) const;
        SR_NODISCARD bool FindRandomPoint(uint32_t agentType, const SR_MATH_NS::FVector3& center, float_t radius, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const;

        void UpdatePathQueues(uint32_t maxIterations);
        /// Наименьшая стоимость типа области: нижняя оценка стоимости пути - прямая, умноженная на неё
        SR_NODISCARD float_t GetMinAreaCost() const noexcept { return m_minAreaCost; }

    private:
        struct TileState {
            uint64_t revision = 0;
            uint64_t appliedRevision = 0;
        };

        struct AgentData {
            NavAgentTypeInfo info;
            /// владеет регион
            INavLayer* pLayer = nullptr;
            SR_HTYPES_NS::FlatHashMap<uint64_t, TileState> tiles;
        };

        SR_NODISCARD static INavLayer* CreateLayer(const NavAgentTypeInfo& agentType, uint32_t maxTiles, const std::array<float_t, SR_NAV_MAX_AREA_TYPES>& areaCosts);
        SR_NODISCARD static uint64_t GetTileKey(int32_t tileX, int32_t tileZ) noexcept;
        SR_NODISCARD bool IsValidAgentType(uint32_t agentType) const;

    private:
        SR_UTILS_NS::Vector<AgentData*> m_agents;
        SR_UTILS_NS::Vector<SR_UTILS_NS::StringAtom> m_areaNames;
        SR_MATH_NS::FVector3 m_anchorPosition;
        SR_MATH_NS::Quaternion m_anchorRotation = SR_MATH_NS::Quaternion::Identity();
        SR_MATH_NS::Quaternion m_anchorInverseRotation = SR_MATH_NS::Quaternion::Identity();
        uint64_t m_revisionCounter = 0;
        uint16_t m_notWalkableAreaMask = 0;
        uint8_t m_defaultArea = 0;
        float_t m_minAreaCost = 1.f;

    };
}

#endif //SR_ENGINE_NAVIGATION_NAVIGATION_REGION_H

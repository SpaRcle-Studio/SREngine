//
// Created by Monika on 24.12.2026.
//

#include <Navigation/NavigationRegion.h>
#include <Navigation/RecastNavLayer.h>

namespace SR_NAVIGATION_NS {
    NavigationRegion::~NavigationRegion() {
        Clear();
    }

    bool NavigationRegion::Init(const SR_UTILS_NS::Vector<NavAgentTypeInfo>& agentTypes, const SR_UTILS_NS::Vector<NavAreaTypeInfo>& areaTypes,
        const SR_MATH_NS::FVector3& anchorPosition, const SR_MATH_NS::Quaternion& anchorRotation, uint32_t maxTiles)
    {
        SR_TRACY_ZONE;

        Clear();

        if (agentTypes.empty()) {
            SR_ERROR("NavigationRegion::Init() : no agent types!");
            return false;
        }

        if (areaTypes.size() > SR_NAV_MAX_AREA_TYPES) {
            SR_WARN("NavigationRegion::Init() : {} area types, only the first {} are used!", areaTypes.size(), SR_NAV_MAX_AREA_TYPES);
        }

        const auto areaCount = static_cast<uint8_t>(SR_MIN(areaTypes.size(), static_cast<SR_UTILS_NS::SizeType>(SR_NAV_MAX_AREA_TYPES)));

        std::array<float_t, SR_NAV_MAX_AREA_TYPES> areaCosts;
        areaCosts.fill(1.f);

        m_notWalkableAreaMask = 0;
        m_defaultArea = SR_NAV_NO_AREA;
        m_minAreaCost = SR_FLOAT_MAX;
        for (uint8_t area = 0; area < areaCount; ++area) {
            areaCosts[area] = areaTypes[area].cost;
            m_areaNames.push_back(areaTypes[area].name);

            if (areaTypes[area].notWalkable) {
                m_notWalkableAreaMask |= static_cast<uint16_t>(1u << area);
                continue;
            }

            /// Эвристика A* Detour - расстояние, умноженное почти на 1: область дешевле 1 делает её завышенной
            if (areaTypes[area].cost < 1.f) {
                SR_WARN("NavigationRegion::Init() : area type '{}' costs {}, less than 1: paths through it may be not the cheapest",
                    areaTypes[area].name.c_str(), areaTypes[area].cost
                );
            }

            m_minAreaCost = SR_MIN(m_minAreaCost, areaTypes[area].cost);
            if (m_defaultArea == SR_NAV_NO_AREA) {
                m_defaultArea = area;
            }
        }

        if (m_defaultArea == SR_NAV_NO_AREA) {
            SR_ERROR("NavigationRegion::Init() : no walkable area type!");
            return false;
        }

        m_anchorPosition = anchorPosition;
        m_anchorRotation = anchorRotation;
        m_anchorInverseRotation = anchorRotation.Inverse();

        for (auto&& agentType : agentTypes) {
            auto&& pAgent = new AgentData();
            m_agents.push_back(pAgent);

            pAgent->info = agentType;
            pAgent->pLayer = CreateLayer(agentType, maxTiles, areaCosts);

            if (!pAgent->pLayer && agentType.movement == NavMovementType::Ground && NavMesh::IsSupported()) {
                Clear();
                return false;
            }
        }

        return true;
    }

    INavLayer* NavigationRegion::CreateLayer(const NavAgentTypeInfo& agentType, uint32_t maxTiles, const std::array<float_t, SR_NAV_MAX_AREA_TYPES>& areaCosts) {
        if (agentType.movement != NavMovementType::Ground || !NavMesh::IsSupported()) {
            return nullptr;
        }

        auto&& pLayer = new RecastNavLayer();
        if (!pLayer->Init(agentType, maxTiles, areaCosts)) {
            delete pLayer;
            return nullptr;
        }

        return pLayer;
    }

    void NavigationRegion::Clear() {
        for (auto&& pAgent : m_agents) {
            delete pAgent->pLayer;
            delete pAgent;
        }
        m_agents.clear();
        m_areaNames.clear();
    }

    int32_t NavigationRegion::FindAreaType(SR_UTILS_NS::StringAtom name) const {
        for (SR_UTILS_NS::SizeType i = 0; i < m_areaNames.size(); ++i) {
            if (m_areaNames[i] == name) {
                return static_cast<int32_t>(i);
            }
        }

        return SR_ID_INVALID;
    }

    uint32_t NavigationRegion::SetVolumePassable(const NavConvexVolume& volume, bool isPassable) {
        uint32_t count = 0;
        for (auto&& pAgent : m_agents) {
            if (pAgent->pLayer) {
                count += pAgent->pLayer->SetVolumePassable(volume, isPassable);
            }
        }
        return count;
    }

    uint32_t NavigationRegion::SetVolumePassable(uint32_t agentType, const NavConvexVolume& volume, bool isPassable, int32_t tileX, int32_t tileZ) {
        auto&& pLayer = GetLayer(agentType);
        return pLayer ? pLayer->SetVolumePassable(volume, isPassable, tileX, tileZ) : 0;
    }

    int32_t NavigationRegion::FindAgentType(SR_UTILS_NS::StringAtom name) const {
        for (SR_UTILS_NS::SizeType i = 0; i < m_agents.size(); ++i) {
            if (m_agents[i]->info.name == name) {
                return static_cast<int32_t>(i);
            }
        }

        return SR_ID_INVALID;
    }

    const NavAgentTypeInfo& NavigationRegion::GetAgentType(uint32_t agentType) const {
        SRAssert(IsValidAgentType(agentType));
        return m_agents[agentType]->info;
    }

    const INavLayer* NavigationRegion::GetLayer(uint32_t agentType) const {
        return IsValidAgentType(agentType) ? m_agents[agentType]->pLayer : nullptr;
    }

    INavLayer* NavigationRegion::GetLayer(uint32_t agentType) {
        return IsValidAgentType(agentType) ? m_agents[agentType]->pLayer : nullptr;
    }

    SR_MATH_NS::FVector3 NavigationRegion::ToLocal(const SR_MATH_NS::FVector3& position) const {
        return m_anchorInverseRotation * (position - m_anchorPosition);
    }

    SR_MATH_NS::FVector3 NavigationRegion::ToWorld(const SR_MATH_NS::FVector3& localPosition) const {
        return m_anchorPosition + m_anchorRotation * localPosition;
    }

    SR_MATH_NS::FVector3 NavigationRegion::ToWorldDirection(const SR_MATH_NS::FVector3& localDirection) const {
        return m_anchorRotation * localDirection;
    }

    void NavigationRegion::GetTileCoord(uint32_t agentType, const SR_MATH_NS::FVector3& position, int32_t& tileX, int32_t& tileZ) const {
        tileX = 0;
        tileZ = 0;

        if (auto&& pLayer = GetLayer(agentType)) {
            pLayer->GetTileCoord(ToLocal(position), tileX, tileZ);
        }
    }

    NavTileBuildConfig NavigationRegion::GetBuildConfig(uint32_t agentType, int32_t tileX, int32_t tileZ) const {
        NavTileBuildConfig config;

        if (IsValidAgentType(agentType)) {
            config.agentType = m_agents[agentType]->info;
        }

        if (auto&& pLayer = GetLayer(agentType)) {
            config.origin = pLayer->GetTileOrigin();
            config.maxPolys = pLayer->GetMaxPolysPerTile();
        }

        config.notWalkableAreaMask = m_notWalkableAreaMask;
        config.defaultArea = m_defaultArea;
        config.tileX = tileX;
        config.tileZ = tileZ;

        return config;
    }

    uint64_t NavigationRegion::MarkTileDirty(uint32_t agentType, int32_t tileX, int32_t tileZ) {
        if (!GetLayer(agentType)) {
            return 0;
        }

        /// Счётчик общий на регион: у тайла, выгруженного и загруженного снова, ревизии не повторяются
        auto&& state = m_agents[agentType]->tiles[GetTileKey(tileX, tileZ)];
        state.revision = ++m_revisionCounter;
        return state.revision;
    }

    bool NavigationRegion::IsTileDirty(uint32_t agentType, int32_t tileX, int32_t tileZ) const {
        if (!IsValidAgentType(agentType)) {
            return false;
        }

        auto&& tiles = m_agents[agentType]->tiles;
        auto&& pIt = tiles.find(GetTileKey(tileX, tileZ));
        return pIt != tiles.end() && pIt->second.appliedRevision < pIt->second.revision;
    }

    uint64_t NavigationRegion::GetTileRevision(uint32_t agentType, int32_t tileX, int32_t tileZ) const {
        if (!IsValidAgentType(agentType)) {
            return 0;
        }

        auto&& tiles = m_agents[agentType]->tiles;
        auto&& pIt = tiles.find(GetTileKey(tileX, tileZ));
        return pIt != tiles.end() ? pIt->second.revision : 0;
    }

    bool NavigationRegion::ApplyTile(uint32_t agentType, int32_t tileX, int32_t tileZ, uint64_t revision, NavTileData&& data) {
        SR_TRACY_ZONE;

        auto&& pLayer = GetLayer(agentType);
        if (!pLayer) {
            return false;
        }

        if (!data.IsEmpty() && (data.GetTileX() != tileX || data.GetTileZ() != tileZ)) {
            SR_ERROR("NavigationRegion::ApplyTile() : tile data ({}, {}) is applied to tile ({}, {})!", data.GetTileX(), data.GetTileZ(), tileX, tileZ);
            return false;
        }

        auto&& agent = *m_agents[agentType];

        /// Тайл выгрузили, пока шла сборка: результат не применяется
        auto&& pIt = agent.tiles.find(GetTileKey(tileX, tileZ));
        if (pIt == agent.tiles.end()) {
            return false;
        }
        auto&& state = pIt->second;

        if (revision < state.appliedRevision) {
            return state.appliedRevision >= state.revision;
        }

        pLayer->RemoveTile(tileX, tileZ);
        if (!data.IsEmpty() && !pLayer->SetTile(std::move(data))) {
            SR_ERROR("NavigationRegion::ApplyTile() : failed to add tile ({}, {}) of agent type '{}'!", tileX, tileZ, agent.info.name);
            return false;
        }

        state.appliedRevision = revision;
        return state.appliedRevision >= state.revision;
    }

    void NavigationRegion::RemoveTile(uint32_t agentType, int32_t tileX, int32_t tileZ) {
        auto&& pLayer = GetLayer(agentType);
        if (!pLayer) {
            return;
        }

        pLayer->RemoveTile(tileX, tileZ);
        m_agents[agentType]->tiles.erase(GetTileKey(tileX, tileZ));
    }

    bool NavigationRegion::FindPath(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavPath& path) const {
        path.Clear();

        auto&& pLayer = GetLayer(agentType);
        if (!pLayer || !pLayer->FindPath(ToLocal(from), ToLocal(to), filter, path)) {
            return false;
        }

        for (auto&& point : path.points) {
            point.position = ToWorld(point.position);
        }

        return true;
    }

    bool NavigationRegion::FindNearestPoint(uint32_t agentType, const SR_MATH_NS::FVector3& point, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const {
        auto&& pLayer = GetLayer(agentType);
        if (!pLayer || !pLayer->FindNearestPoint(ToLocal(point), filter, result)) {
            return false;
        }

        result = ToWorld(result);
        return true;
    }

    bool NavigationRegion::Raycast(uint32_t agentType, const SR_MATH_NS::FVector3& from, const SR_MATH_NS::FVector3& to, const NavQueryFilter& filter, NavRaycastHit& hit) const {
        auto&& pLayer = GetLayer(agentType);
        if (!pLayer || !pLayer->Raycast(ToLocal(from), ToLocal(to), filter, hit)) {
            return false;
        }

        hit.position = ToWorld(hit.position);
        hit.normal = ToWorldDirection(hit.normal);
        return true;
    }

    bool NavigationRegion::FindRandomPoint(uint32_t agentType, const SR_MATH_NS::FVector3& center, float_t radius, const NavQueryFilter& filter, SR_MATH_NS::FVector3& result) const {
        auto&& pLayer = GetLayer(agentType);
        if (!pLayer || !pLayer->FindRandomPoint(ToLocal(center), radius, filter, result)) {
            return false;
        }

        result = ToWorld(result);
        return true;
    }

    void NavigationRegion::UpdatePathQueues(uint32_t maxIterations) {
        SR_TRACY_ZONE;

        uint32_t pendingLayers = 0;
        for (auto&& pAgent : m_agents) {
            pendingLayers += pAgent->pLayer && pAgent->pLayer->GetPendingPathCount() > 0 ? 1 : 0;
        }

        uint32_t budget = maxIterations;
        for (auto&& pAgent : m_agents) {
            if (!pAgent->pLayer || pAgent->pLayer->GetPendingPathCount() == 0 || budget == 0) {
                continue;
            }

            const uint32_t share = SR_MAX(budget / SR_MAX(pendingLayers, 1u), 1u);
            budget -= SR_MIN(pAgent->pLayer->UpdatePaths(share), budget);
            pendingLayers = pendingLayers > 0 ? pendingLayers - 1 : 0;
        }
    }

    uint64_t NavigationRegion::GetTileKey(int32_t tileX, int32_t tileZ) noexcept {
        return (static_cast<uint64_t>(static_cast<uint32_t>(tileX)) << 32) | static_cast<uint64_t>(static_cast<uint32_t>(tileZ));
    }

    bool NavigationRegion::IsValidAgentType(uint32_t agentType) const {
        return agentType < m_agents.size();
    }
}
